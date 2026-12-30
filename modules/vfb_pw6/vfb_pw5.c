/*
 * vfb_pw5: Minimal double-buffered virtual RGBA8888 / RGB565 framebuffer
 * for running Android on Kindle PW6 (bellatrix4 / 5.15.41-lab126). Same driver as
 * modules/vfb_pw5; only the default size differs. The names stay vfb_pw5 so the
 * start scripts and pw5-eink-bridge find it.
 *
 * Uses ONLY exported vmlinux symbols (zero kallsyms dependency).
 * Exposes /dev/fb1 (major 29, minor 1), mapped into Android's chroot as
 * /dev/graphics/fb0 so SurfaceFlinger renders into 32bpp RGBA8888 while
 * pw5-eink-bridge converts & flushes dirty regions to the real 8bpp E-Ink /dev/fb0.
 */

#include <linux/errno.h>
#include <linux/fb.h>
#include <linux/kernel.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/vmalloc.h>

static int xres = 1272;
module_param(xres, int, 0444);
MODULE_PARM_DESC(xres, "Virtual framebuffer width in pixels (default 1272)");

static int yres = 1696;
module_param(yres, int, 0444);
MODULE_PARM_DESC(yres, "Virtual framebuffer height in pixels (default 1696)");

static int bpp = 32;
module_param(bpp, int, 0444);
MODULE_PARM_DESC(bpp, "Bits per pixel: 32 (RGBA8888) or 16 (RGB565) (default 32)");

static struct fb_info *vfb_info;
static u32 pseudo_palette[16];

static void vfb_setup_color_fields(struct fb_var_screeninfo *var)
{
	if (var->bits_per_pixel == 16) {
		var->red.offset    = 11; var->red.length    = 5; var->red.msb_right    = 0;
		var->green.offset  = 5;  var->green.length  = 6; var->green.msb_right  = 0;
		var->blue.offset   = 0;  var->blue.length   = 5; var->blue.msb_right   = 0;
		var->transp.offset = 0;  var->transp.length = 0; var->transp.msb_right = 0;
	} else {
		/* Android HAL_PIXEL_FORMAT_RGBA_8888 */
		var->bits_per_pixel = 32;
		var->red.offset    = 0;  var->red.length    = 8; var->red.msb_right    = 0;
		var->green.offset  = 8;  var->green.length  = 8; var->green.msb_right  = 0;
		var->blue.offset   = 16; var->blue.length   = 8; var->blue.msb_right   = 0;
		var->transp.offset = 24; var->transp.length = 8; var->transp.msb_right = 0;
	}
}

static int vfb_check_var(struct fb_var_screeninfo *var, struct fb_info *info)
{
	u32 line_len;
	u32 max_yres_v;

	if (var->bits_per_pixel != 16 && var->bits_per_pixel != 32)
		var->bits_per_pixel = 32;

	if (var->xres == 0 || var->yres == 0)
		return -EINVAL;

	if (var->xres != info->var.xres)
		var->xres = info->var.xres;
	if (var->yres != info->var.yres)
		var->yres = info->var.yres;

	var->xres_virtual = var->xres;
	line_len = var->xres_virtual * (var->bits_per_pixel / 8);
	if (line_len == 0)
		return -EINVAL;

	max_yres_v = info->fix.smem_len / line_len;
	if (var->yres_virtual < var->yres)
		var->yres_virtual = var->yres;
	if (var->yres_virtual > max_yres_v)
		var->yres_virtual = max_yres_v;

	if (var->xoffset + var->xres > var->xres_virtual)
		var->xoffset = 0;
	if (var->yoffset + var->yres > var->yres_virtual)
		var->yoffset = 0;

	var->grayscale = 0;
	var->nonstd = 0;
	vfb_setup_color_fields(var);
	return 0;
}

static int vfb_set_par(struct fb_info *info)
{
	info->fix.line_length = info->var.xres_virtual * (info->var.bits_per_pixel / 8);
	return 0;
}

static int vfb_pan_display(struct fb_var_screeninfo *var, struct fb_info *info)
{
	if (var->xoffset + info->var.xres > info->var.xres_virtual ||
	    var->yoffset + info->var.yres > info->var.yres_virtual)
		return -EINVAL;

	info->var.xoffset = var->xoffset;
	info->var.yoffset = var->yoffset;
	return 0;
}

static int vfb_setcolreg(u_int regno, u_int red, u_int green, u_int blue,
			 u_int transp, struct fb_info *info)
{
	u32 v;

	if (regno >= 16)
		return 1;

	if (info->fix.visual == FB_VISUAL_TRUECOLOR) {
		red   >>= (16 - info->var.red.length);
		green >>= (16 - info->var.green.length);
		blue  >>= (16 - info->var.blue.length);
		transp >>= (16 - info->var.transp.length);
		v = (red    << info->var.red.offset) |
		    (green  << info->var.green.offset) |
		    (blue   << info->var.blue.offset) |
		    (transp << info->var.transp.offset);
		((u32 *)info->pseudo_palette)[regno] = v;
	}
	return 0;
}

static int vfb_blank(int blank, struct fb_info *info)
{
	(void)blank;
	(void)info;
	return 0;
}

static int vfb_mmap(struct fb_info *info, struct vm_area_struct *vma)
{
	return remap_vmalloc_range(vma, info->screen_base, vma->vm_pgoff);
}

static struct fb_ops vfb_ops = {
	.owner          = THIS_MODULE,
	.fb_check_var   = vfb_check_var,
	.fb_set_par     = vfb_set_par,
	.fb_pan_display = vfb_pan_display,
	.fb_setcolreg   = vfb_setcolreg,
	.fb_blank       = vfb_blank,
	.fb_mmap        = vfb_mmap,
};

static int __init vfb_pw5_init(void)
{
	u32 line_len;
	unsigned long smem_len;
	void *fb_mem;
	int ret;

	if (bpp != 16 && bpp != 32)
		bpp = 32;
	if (xres < 64 || yres < 64 || xres > 4096 || yres > 4096) {
		pr_err("vfb_pw5: invalid resolution %dx%d\n", xres, yres);
		return -EINVAL;
	}

	line_len = (u32)xres * (u32)(bpp / 8);
	/* Double-buffered for Android SurfaceFlinger page flipping */
	smem_len = PAGE_ALIGN((unsigned long)line_len * (unsigned long)yres * 2UL);

	fb_mem = vmalloc_user(smem_len);
	if (!fb_mem) {
		pr_err("vfb_pw5: vmalloc_user(%lu) failed\n", smem_len);
		return -ENOMEM;
	}
	/* Initialize white background (0xFF) so screen starts clean */
	memset(fb_mem, 0xFF, smem_len);

	vfb_info = framebuffer_alloc(0, NULL);
	if (!vfb_info) {
		vfree(fb_mem);
		return -ENOMEM;
	}

	vfb_info->screen_base = (char __iomem *)fb_mem;
	vfb_info->screen_size = smem_len;
	vfb_info->fbops = &vfb_ops;
	vfb_info->pseudo_palette = pseudo_palette;
	vfb_info->flags = FBINFO_DEFAULT;

	strlcpy(vfb_info->fix.id, "vfb_pw5", sizeof(vfb_info->fix.id));
	vfb_info->fix.smem_start = 0;
	vfb_info->fix.smem_len = smem_len;
	vfb_info->fix.type = FB_TYPE_PACKED_PIXELS;
	vfb_info->fix.visual = FB_VISUAL_TRUECOLOR;
	vfb_info->fix.xpanstep = 0;
	vfb_info->fix.ypanstep = 1;
	vfb_info->fix.ywrapstep = 0;
	vfb_info->fix.line_length = line_len;
	vfb_info->fix.accel = FB_ACCEL_NONE;

	vfb_info->var.xres = xres;
	vfb_info->var.yres = yres;
	vfb_info->var.xres_virtual = xres;
	vfb_info->var.yres_virtual = yres * 2;
	vfb_info->var.xoffset = 0;
	vfb_info->var.yoffset = 0;
	vfb_info->var.bits_per_pixel = bpp;
	vfb_info->var.grayscale = 0;
	vfb_info->var.activate = FB_ACTIVATE_NOW;
	vfb_info->var.height = -1;
	vfb_info->var.width = -1;
	vfb_info->var.pixclock = 10000;
	vfb_info->var.vmode = FB_VMODE_NONINTERLACED;
	vfb_setup_color_fields(&vfb_info->var);

	ret = fb_alloc_cmap(&vfb_info->cmap, 256, 0);
	if (ret < 0) {
		framebuffer_release(vfb_info);
		vfree(fb_mem);
		vfb_info = NULL;
		return ret;
	}

	ret = register_framebuffer(vfb_info);
	if (ret < 0) {
		fb_dealloc_cmap(&vfb_info->cmap);
		framebuffer_release(vfb_info);
		vfree(fb_mem);
		vfb_info = NULL;
		return ret;
	}

	pr_info("vfb_pw5: fb%d ready (%dx%d, yres_v=%d, %dbpp, smem=%lu)\n",
		vfb_info->node, xres, yres, yres * 2, bpp, smem_len);
	return 0;
}

static void __exit vfb_pw5_exit(void)
{
	if (vfb_info) {
		void *fb_mem = (void *)vfb_info->screen_base;
		unregister_framebuffer(vfb_info);
		fb_dealloc_cmap(&vfb_info->cmap);
		framebuffer_release(vfb_info);
		vfree(fb_mem);
		vfb_info = NULL;
	}
	pr_info("vfb_pw5: unloaded\n");
}

module_init(vfb_pw5_init);
module_exit(vfb_pw5_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Virtual double-buffered RGBA8888 framebuffer for Android on Kindle PW6 5.15.41-lab126");
MODULE_AUTHOR("Kindle PW5/PW6 port");
