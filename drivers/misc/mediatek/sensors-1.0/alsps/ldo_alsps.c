/*add psensor vdd3 compile by luozeng at 2021.3.24 start*/
#include <linux/delay.h>
#include <linux/gpio.h>
#include <linux/of_gpio.h>
#include <linux/of_platform.h>



#include <linux/regulator/consumer.h>

#include <linux/module.h>
#include <linux/printk.h>
#include <linux/signal.h>
#include <linux/init.h>
#include <linux/poll.h>
#include <linux/bug.h>
#include <linux/types.h>
#include <linux/param.h>
#include <linux/errno.h>
#include <linux/input.h>
#include <linux/workqueue.h>
#include <linux/interrupt.h>
#include <linux/mm.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/miscdevice.h>
#include <linux/fb.h>
#include <linux/notifier.h>
#ifdef CONFIG_PM_WAKELOCKS
#include <linux/pm_wakeup.h>
#else
#include <linux/wakelock.h>
#endif

#ifdef CONFIG_COMPAT
#include <linux/compat.h>
#endif

#define ALSPS_LDO_NODE  "mediatek,alsps_ldo_enable"

int alsps_ldo3_driver_init(void)
{
	struct device_node *dev_node;
	enum of_gpio_flags flags;
	int gpio, err;

	dev_node = of_find_compatible_node(NULL, NULL, ALSPS_LDO_NODE);
	if (!dev_node) {
		pr_debug("%s: no ALSPS LDO node\n", __func__);
		return -ENODEV;
	}

	gpio = of_get_named_gpio_flags(dev_node, "alsps,ldoen_gpio", 0, &flags);
	of_node_put(dev_node);
	if (gpio < 0) {
		pr_err("%s: cannot get ALSPS LDO GPIO: %d\n", __func__, gpio);
		return gpio;
	}
	if (!gpio_is_valid(gpio)) {
		pr_err("%s: invalid ALSPS LDO GPIO: %d\n", __func__, gpio);
		return -EINVAL;
	}

	err = gpio_request(gpio, "alsps_gpio_ldoen_pin");
	if (err) {
		pr_err("%s: cannot request ALSPS LDO GPIO: %d\n", __func__, err);
		return err;
	}

	err = gpio_direction_output(gpio, 1);
	if (err) {
		pr_err("%s: cannot drive ALSPS LDO GPIO: %d\n", __func__, err);
		gpio_free(gpio);
	}

	return err;
}
/*add psensor vdd3 compile by luozeng at 2021.3.24 end*/
