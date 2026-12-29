/* PW5: /dev/ion with one heap made of ordinary pages. Same as ion_dummy_driver.c, without its 8 MB of reserved memory. */
#include <linux/module.h>
#include <linux/err.h>
#include "ion.h"
#include "ion_priv.h"

struct ion_device *g_ion_device;	/* name used by the core */
#define idev g_ion_device
static struct ion_heap *heap;
static struct ion_platform_heap system_heap = {
	.id = ION_HEAP_TYPE_SYSTEM, .type = ION_HEAP_TYPE_SYSTEM, .name = "system",
};

static int __init ion_pw5_init(void)
{
	idev = ion_device_create(NULL);
	if (IS_ERR(idev))
		return PTR_ERR(idev);
	heap = ion_heap_create(&system_heap);
	if (IS_ERR_OR_NULL(heap)) {
		ion_device_destroy(idev);
		return heap ? PTR_ERR(heap) : -ENOMEM;
	}
	ion_device_add_heap(idev, heap);
	return 0;
}
module_init(ion_pw5_init);
/* No exit: the heap's memory shrinker cannot be unregistered in this version, so the module stays loaded. */
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ION for Android on the Kindle PW5");

/* Heaps that need memory set aside at boot, which cannot be done from a module */
#define NO_HEAP(n) \
	struct ion_heap *ion_##n##_heap_create(struct ion_platform_heap *h) { return ERR_PTR(-EINVAL); } \
	void ion_##n##_heap_destroy(struct ion_heap *h) { }
NO_HEAP(carveout)
NO_HEAP(chunk)
NO_HEAP(cma)
