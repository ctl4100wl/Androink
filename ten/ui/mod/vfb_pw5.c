/*
 * Test only: stands in for vfb_pw5.ko in QEMU, with the picture on QEMU's own window (-device ramfb) and
 * mouse clicks turned into touches. The memory is what "mem=" keeps from Linux at the end of RAM.
 */
#include <linux/delay.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/io.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/slab.h>

static int xres = 1236, yres = 1648, bpp = 32;
static ulong base = 0x40000000UL + (474UL << 20);
module_param(xres, int, 0444); module_param(yres, int, 0444); module_param(bpp, int, 0444); module_param(base, ulong, 0444);

/* ---- QEMU's configuration device */
#define FW 0x09020000
struct fw_file { __be32 size; __be16 select; u16 res; char name[56]; } __packed;
struct ramfb_cfg { __be64 addr; __be32 fourcc, flags, width, height, stride; } __packed;
struct fw_dma { __be32 control, length; __be64 address; } __packed;
static void __iomem *fw;
static u16 key;
static void __iomem *page;
static struct { struct fw_dma d; struct ramfb_cfg c; } *cmd;	/* low memory, one page */

static void show(unsigned int line)
{
	int n = 100000;
	if (page) { writel(line, page); return; }	/* view.c shows the picture: only tell it which half */
	cmd->c.addr = cpu_to_be64((u64)base + line * xres * 4);
	cmd->c.fourcc = cpu_to_be32(0x34324258);	/* "XB24": bytes R G B x */
	cmd->c.flags = 0;
	cmd->c.width = cpu_to_be32(xres); cmd->c.height = cpu_to_be32(yres); cmd->c.stride = cpu_to_be32(xres * 4);
	cmd->d.length = cpu_to_be32(sizeof(cmd->c));
	cmd->d.address = cpu_to_be64(virt_to_phys(&cmd->c));
	cmd->d.control = cpu_to_be32((key << 16) | 0x18);	/* select, write */
	wmb();
	__raw_writel(0, fw + 16);
	__raw_writel((__force u32)cpu_to_be32(virt_to_phys(&cmd->d)), fw + 20);
	while ((READ_ONCE(cmd->d.control) & ~cpu_to_be32(1)) && --n) cpu_relax();
}

static int find_key(void)
{
	u32 i, k, count = 0;
	struct fw_file f;
	__raw_writew((__force u16)cpu_to_be16(0x19), fw + 8);
	for (i = 0; i < 4; i++) count = count << 8 | __raw_readb(fw);
	for (i = 0; i < count; i++) {
		for (k = 0; k < sizeof(f); k++) ((u8 *)&f)[k] = __raw_readb(fw);
		if (!strcmp(f.name, "etc/ramfb")) { key = be16_to_cpu(f.select); return 0; }
	}
	return -ENODEV;
}

/* ---- framebuffer */
static u32 palette[16];
static int fb_check(struct fb_var_screeninfo *v, struct fb_info *i)
{
	v->xres = v->xres_virtual = xres; v->yres = yres; v->yres_virtual = yres * 2;
	if (v->yoffset > yres) v->yoffset = 0;
	v->xoffset = 0; v->bits_per_pixel = 32;
	v->red.offset = 0; v->green.offset = 8; v->blue.offset = 16; v->transp.offset = 24;
	v->red.length = v->green.length = v->blue.length = v->transp.length = 8;
	return 0;
}
static int fb_pan(struct fb_var_screeninfo *v, struct fb_info *i)
{
	if (v->yoffset > yres) return -EINVAL;
	i->var.yoffset = v->yoffset;
	show(v->yoffset);
	return 0;
}
static int fb_map(struct fb_info *i, struct vm_area_struct *vma)
{
	return vm_iomap_memory(vma, base, i->fix.smem_len);
}
static int fb_blank_(int b, struct fb_info *i) { return 0; }
static struct fb_ops ops = { .owner = THIS_MODULE, .fb_check_var = fb_check, .fb_pan_display = fb_pan, .fb_mmap = fb_map, .fb_blank = fb_blank_ };

/* ---- mouse to touch. Android ignores a tablet that has buttons but no BTN_TOUCH. */
static struct input_dev *touch;
static int tx, ty, pressed, sent;
static void ev(struct input_handle *h, unsigned int type, unsigned int code, int value)
{
	if (type == EV_ABS && code == ABS_X) tx = value;
	else if (type == EV_ABS && code == ABS_Y) ty = value;
	else if (type == EV_KEY && code == BTN_LEFT) pressed = !!value;
	else if (type == EV_SYN && code == SYN_REPORT && (pressed || sent)) {
		input_report_abs(touch, ABS_X, tx); input_report_abs(touch, ABS_Y, ty);
		input_report_key(touch, BTN_TOUCH, pressed); input_sync(touch);
		sent = pressed;
	}
}
static int con(struct input_handler *hr, struct input_dev *dev, const struct input_device_id *id)
{
	struct input_handle *h;
	int e;
	if (dev == touch) return -ENODEV;
	h = kzalloc(sizeof(*h), GFP_KERNEL);
	if (!h) return -ENOMEM;
	h->dev = dev; h->handler = hr; h->name = "pw5touch";
	e = input_register_handle(h);
	if (!e) { e = input_open_device(h); if (e) input_unregister_handle(h); }
	if (!e) input_grab_device(h);	/* else Android also sees a mouse, and the two disturb each other */
	if (e) kfree(h);
	return e;
}
static void dis(struct input_handle *h) { input_release_device(h); input_close_device(h); input_unregister_handle(h); kfree(h); }
static const struct input_device_id ids[] = {
	{ .flags = INPUT_DEVICE_ID_MATCH_EVBIT | INPUT_DEVICE_ID_MATCH_ABSBIT | INPUT_DEVICE_ID_MATCH_KEYBIT, .evbit = { BIT_MASK(EV_ABS) },
	  .absbit = { BIT_MASK(ABS_X) }, .keybit = { [BIT_WORD(BTN_LEFT)] = BIT_MASK(BTN_LEFT) } }, { } };
static struct input_handler handler = { .event = ev, .connect = con, .disconnect = dis, .name = "pw5touch", .id_table = ids };

static int __init start(void)
{
	struct fb_info *i;
	unsigned long len = PAGE_ALIGN(xres * yres * 8UL);
	int e;
	fw = ioremap(FW, 0x18);
	cmd = (void *)get_zeroed_page(GFP_KERNEL);
	i = framebuffer_alloc(0, NULL);
	if (!fw || !cmd || !i) return -ENOMEM;
	if (find_key()) page = ioremap(base + len, 4096);	/* no -device ramfb */
	i->screen_base = ioremap_wc(base, len);
	if (!i->screen_base) return -ENOMEM;
	memset_io(i->screen_base, 0, len);
	i->screen_size = len; i->fbops = &ops; i->pseudo_palette = palette;
	strcpy(i->fix.id, "vfb_pw5"); i->fix.smem_start = base; i->fix.smem_len = len;
	i->fix.visual = FB_VISUAL_TRUECOLOR; i->fix.ypanstep = 1; i->fix.line_length = xres * 4;
	i->var.height = i->var.width = -1; i->var.pixclock = 10000;
	fb_check(&i->var, i);
	e = fb_alloc_cmap(&i->cmap, 256, 0);
	if (!e) e = register_framebuffer(i);
	if (e) return e;
	show(0);
	touch = input_allocate_device();
	if (!touch) return -ENOMEM;
	touch->name = "pw5-mouse-touch"; touch->id.bustype = BUS_VIRTUAL;
	__set_bit(INPUT_PROP_DIRECT, touch->propbit);
	input_set_capability(touch, EV_KEY, BTN_TOUCH);
	input_set_abs_params(touch, ABS_X, 0, 0x7fff, 0, 0); input_set_abs_params(touch, ABS_Y, 0, 0x7fff, 0, 0);
	e = input_register_device(touch);
	return e ? e : input_register_handler(&handler);
}
module_init(start);
MODULE_LICENSE("GPL");
