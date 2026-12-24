#include <linux/module.h>
#include <linux/poll.h>
#include <linux/fs.h>
#include <linux/errno.h>
#include <linux/miscdevice.h>
#include <linux/kernel.h>
#include <linux/major.h>
#include <linux/mutex.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/stat.h>
#include <linux/init.h>
#include <linux/device.h>
#include <linux/tty.h>
#include <linux/kmod.h>
#include <linux/gfp.h>
#include <linux/gpio/consumer.h>
#include <linux/platform_device.h>
#include <linux/of_gpio.h>
#include <linux/of_irq.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/slab.h>
#include <linux/fcntl.h>
#include <linux/timer.h>
#include <linux/workqueue.h>
#include <asm/current.h>
#include <linux/delay.h>
#include <linux/uaccess.h>

/*
 * DHT11 设备树
 dht11{
    .compatible = "100ask,dht11";
    gpios = <&gpio4 19 GPIO_ACTIVE_HIGH>;
 }
 */

 
static int major;
static struct class *dht11_class;
static struct gpio_desc *dht11_data_pin;

static void send_start_signal(void)
{
    mdelay(30);
	gpiod_set_value(dht11_data_pin, 0);
	mdelay(20);
	gpiod_set_value(dht11_data_pin, 1);
	udelay(40);	
	gpiod_direction_input(dht11_data_pin);	
	udelay(2);	
}

static int wait_ready(void)
{
    int timeout_us = 20000;

	/* 等待低电平 */
	while (gpiod_get_value(dht11_data_pin) && --timeout_us)
	{
		udelay(1);
	}
	if (!timeout_us)
	{
		return -1;
	}

	/* 现在是低电平 */
	/* 等待高电平 */
	timeout_us = 20000;
	while (!gpiod_get_value(dht11_data_pin) && --timeout_us)
	{
		udelay(1);
	}
	if (!timeout_us)
	{
		return -1;
	}

	/* 现在是高电平 */
	/* 等待低电平 */
	timeout_us = 20000;
	while (gpiod_get_value(dht11_data_pin) && --timeout_us)
	{
		udelay(1);
	}
	if (!timeout_us)
	{
		return -1;
	}
	
	return 0;	
}

static int read_byte(unsigned char *byte)
{
    int i;
	int us = 0;
	unsigned char data = 0;
	int timeout_us = 200;
	
	for (i = 0; i <8; i++)
	{
		/* 现在是低电平 */
		/* 等待高电平 */
		timeout_us = 400;
		while (!gpiod_get_value(dht11_data_pin) && --timeout_us)
		{
			udelay(1);
		}
		if (!timeout_us)
		{
			return -1;
		}

		/* 现在是高电平 */
		/* 等待低电平,累加高电平的时间 */
		timeout_us = 200;
		us = 0;

		udelay(40);
		/*while (gpiod_get_value(dht11_data_pin) && --timeout_us)
		{
			udelay(1);
			us++;
		}*/

		if (gpiod_get_value(dht11_data_pin))
		{
			/* get bit 1 */
			data = (data << 1) | 1;

			/* 当前位的高电平未结束, 等待 */
			timeout_us = 400;
			us = 0;
			while (gpiod_get_value(dht11_data_pin) && --timeout_us)
			{
				udelay(1);
				us++;
			}
			if (!timeout_us)
			{
				printk("%s %s line %d\n", __FILE__, __FUNCTION__, __LINE__);
				return -1;
			}
			
		}
		else
		{
			/* get bit 0 */
			data = (data << 1) | 0;
		}
		
	}

	*byte = data;
	return 0;
}



static ssize_t dht11_drv_read(struct file *file, char __user *buf, size_t size, loff_t *offset)
{
    // Implement the read functionality for DHT11 sensor

    //int us = 0;
    unsigned long flag;
    int i = 0;
    unsigned char data[5] = {0};

    if (size != 4)
        return -EINVAL;

    //关中断
    local_irq_save(flag);

	gpiod_direction_output(dht11_data_pin, 1);
    //send start signal
    send_start_signal();
    //wait for response
    if(wait_ready()) {
        local_irq_restore(flag);
		printk("err in response\n");
        return -EAGAIN;
    }

    //read data
    for(i = 0; i < 5; i++)
    {
        if(read_byte(&data[i])) {
            local_irq_restore(flag);
			printk("err in read_byte\n");
            return -EAGAIN;
        }
    }

	gpiod_direction_input(dht11_data_pin);	
    //回复中断
    local_irq_restore(flag);

    //check data
	//printk("data: %d.%d, %d.%d, checksum: %d\n", data[0], data[1], data[2], data[3], data[4]);
    if (data[4] != (u8)(data[0] + data[1] + data[2] + data[3])) {
		printk("checksum error");
        return -EAGAIN;
    }
    if (copy_to_user(buf, data, 4))
        return -EFAULT;

    return 4;
}

static struct file_operations dht11_fops = {
    .owner = THIS_MODULE,
    .read = dht11_drv_read,
};


static int dht11_probe(struct platform_device *pdev)
{
    struct device *device;

    dht11_data_pin = gpiod_get(&pdev->dev, NULL, GPIOD_OUT_HIGH);
    if (IS_ERR(dht11_data_pin)) {
        dev_err(&pdev->dev, "failed to get DATA GPIO: %ld\n",
                PTR_ERR(dht11_data_pin));
        return PTR_ERR(dht11_data_pin);
    }

    device = device_create(dht11_class, NULL, MKDEV(major, 0), NULL, "mydht11");
    if (IS_ERR(device)) {
        gpiod_put(dht11_data_pin);
        return PTR_ERR(device);
    }

    dev_info(&pdev->dev, "DATA GPIO acquired, /dev/mydht11 registered\n");
    return 0;
}


static int dht11_remove(struct platform_device *pdev)
{
    // Clean up resources
    printk("dht11 remove\n");
    gpiod_put(dht11_data_pin);
    device_destroy(dht11_class, MKDEV(major, 0));
    return 0;
}

static const struct of_device_id ask100_dht11[] = {
    {.compatible = "100ask,dht11"},
    { },
};


static struct platform_driver dht11_drv = {
    .probe = dht11_probe,
    .remove = dht11_remove,
    .driver = {
        .name = "100ask_dht11",
        .of_match_table = ask100_dht11,
    }
};

static int __init dht11_init(void)
{
	int err;
    printk("dht11 init\n");

    // Register the platform driver
    major = register_chrdev(0, "dht11", &dht11_fops);
    dht11_class = class_create(THIS_MODULE, "dht11_class");
    if(IS_ERR(dht11_class)) {
        unregister_chrdev(major, "dht11");
        return PTR_ERR(dht11_class);
    }


    err = platform_driver_register(&dht11_drv);
    return err;
}


static void __exit dht11_exit(void)
{
    printk("dht11 exit\n");
    platform_driver_unregister(&dht11_drv);
    class_destroy(dht11_class);
    unregister_chrdev(major, "dht11");
}


module_init(dht11_init);
module_exit(dht11_exit);
MODULE_LICENSE("GPL");
