/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtdevice.h>
#include "board.h"

/* INT at the rising edge of RESET selects the 7-bit address. */
#define GT_ADDR_LOW   0x5d
#define GT_ADDR_HIGH  0x14
#define GT_MODULE_SW1 0x804d
#define GT_PRODUCT    0x8140
#define GT_STATUS     0x814e
#define GT_POINT      0x814f
#define GT_READY      0x80
#define GT_RECORD_LEN 8
#define GT_MAX_POINTS 5

static struct rt_i2c_client *gt;
static struct rt_touch_device touch;
static struct rt_touch_data pointer;
static rt_base_t irq_pin;
static rt_uint8_t irq_trigger;

static rt_err_t gt_read(rt_uint16_t reg, rt_uint8_t *data, rt_uint16_t len)
{
    rt_uint8_t addr[] = { reg >> 8, reg & 0xff };
    struct rt_i2c_msg msgs[] = {
        { gt->client_addr, RT_I2C_WR, sizeof(addr), addr },
        { gt->client_addr, RT_I2C_RD, len, data },
    };
    return rt_i2c_transfer(gt->bus, msgs, 2) == 2 ? RT_EOK : -RT_EIO;
}

static rt_size_t gt_readpoint(rt_touch_t dev, void *buf, rt_size_t len)
{
    rt_uint8_t ack[] = { GT_STATUS >> 8, GT_STATUS & 0xff, 0 };
    rt_uint8_t points[GT_RECORD_LEN * GT_MAX_POINTS];
    rt_uint8_t status, count;
    rt_bool_t pressed = pointer.event == RT_TOUCH_EVENT_DOWN || pointer.event == RT_TOUCH_EVENT_MOVE;

    /* len counts touch records. Leave pending input intact on a short read. */
    if (!buf || !len)
    {
        return 0;
    }
    if (gt_read(GT_STATUS, &status, 1) || !(status & GT_READY))
    {
        return 0;
    }
    count = status & 0x0f;
    if (count && count <= GT_MAX_POINTS && gt_read(GT_POINT, points, count * GT_RECORD_LEN))
    {
        return 0;
    }
    if (rt_i2c_master_send(gt->bus, gt->client_addr, RT_I2C_WR, ack, sizeof(ack)) != sizeof(ack) ||
        count > GT_MAX_POINTS)
    {
        return 0;
    }
    /* Retain the original finger when the controller reorders contacts. */
    for (rt_size_t i = 0; i < count; i++)
    {
        const rt_uint8_t *p = points + i * GT_RECORD_LEN;
        rt_uint16_t x = p[1] | (p[2] << 8);
        rt_uint16_t y = p[3] | (p[4] << 8);
        if ((pressed && pointer.track_id != (p[0] & 0x0f)) || x >= dev->info.range_x || y >= dev->info.range_y)
        {
            continue;
        }
        pointer.track_id = p[0] & 0x0f;
        pointer.x_coordinate = x;
        pointer.y_coordinate = y;
        pointer.width = p[6] ? 255 : p[5];
        pointer.event = pressed ? RT_TOUCH_EVENT_MOVE : RT_TOUCH_EVENT_DOWN;
        pointer.timestamp = rt_tick_get();
        *(struct rt_touch_data *)buf = pointer;
        return 1;
    }
    if (!pressed)
    {
        return 0;
    }
    pointer.event = RT_TOUCH_EVENT_UP;
    pointer.timestamp = rt_tick_get();
    *(struct rt_touch_data *)buf = pointer;
    return 1;
}

static rt_err_t gt_control(rt_touch_t dev, int cmd, void *args)
{
    if (cmd == RT_TOUCH_CTRL_DISABLE_INT || cmd == RT_TOUCH_CTRL_ENABLE_INT)
    {
        if (!(dev->parent.open_flag & RT_DEVICE_FLAG_INT_RX))
        {
            return -RT_EINVAL;
        }
        return rt_pin_irq_enable(irq_pin, cmd == RT_TOUCH_CTRL_ENABLE_INT);
    }
    if (!args)
    {
        return -RT_EINVAL;
    }
    switch (cmd)
    {
    case RT_TOUCH_CTRL_GET_INFO:
        *(struct rt_touch_info *)args = dev->info;
        return RT_EOK;
    case RT_TOUCH_CTRL_GET_ID:
        return gt_read(GT_PRODUCT, args, 4);
    default:
        return -RT_ENOSYS;
    }
}

static const struct rt_touch_ops gt_ops = {
    .touch_readpoint = gt_readpoint,
    .touch_control = gt_control,
};

/* GT911 selects the trigger in its own configuration. Keep the pin IRQ
 * with this device so a polling open never takes ownership of the line. */
static rt_bool_t gt_level_irq(void)
{
    return irq_trigger == PIN_IRQ_MODE_LOW_LEVEL || irq_trigger == PIN_IRQ_MODE_HIGH_LEVEL;
}

static void gt_irq(void *param)
{
    if (gt_level_irq())
    {
        rt_pin_irq_enable(irq_pin, PIN_IRQ_DISABLE);
    }
    rt_hw_touch_isr(param);
}

static rt_err_t gt_open(rt_device_t dev, rt_uint16_t oflag)
{
    rt_err_t err;

    if (!(oflag & RT_DEVICE_FLAG_INT_RX))
    {
        return RT_EOK;
    }
    if (!(dev->flag & RT_DEVICE_FLAG_INT_RX) || (gt_level_irq() && !dev->rx_indicate))
    {
        return -RT_EINVAL;
    }

    err = rt_pin_attach_irq(irq_pin, irq_trigger, gt_irq, &touch);
    if (err == RT_EOK)
    {
        rt_bool_t low = irq_trigger == PIN_IRQ_MODE_FALLING || irq_trigger == PIN_IRQ_MODE_LOW_LEVEL;

        rt_pin_mode(irq_pin, low ? PIN_MODE_INPUT_PULLUP : PIN_MODE_INPUT_PULLDOWN);
        dev->open_flag |= RT_DEVICE_FLAG_INT_RX;
        err = rt_pin_irq_enable(irq_pin, PIN_IRQ_ENABLE);
        if (err != RT_EOK)
        {
            dev->open_flag &= ~RT_DEVICE_FLAG_INT_RX;
            rt_pin_detach_irq(irq_pin);
        }
    }
    /* The device core treats -RT_ENOSYS as a successful open. */
    return err == -RT_ENOSYS ? -RT_EIO : err;
}

static rt_err_t gt_close(rt_device_t dev)
{
    if (dev->open_flag & RT_DEVICE_FLAG_INT_RX)
    {
        rt_pin_irq_enable(irq_pin, PIN_IRQ_DISABLE);
        return rt_pin_detach_irq(irq_pin);
    }
    return RT_EOK;
}

static rt_ssize_t gt_device_read(rt_device_t dev, rt_off_t pos, void *buf, rt_size_t len)
{
    return gt_readpoint((rt_touch_t)dev, buf, len);
}

static rt_err_t gt_device_control(rt_device_t dev, int cmd, void *args)
{
    return gt_control((rt_touch_t)dev, cmd, args);
}

#ifdef RT_USING_DEVICE_OPS
static const struct rt_device_ops gt_device_ops = {
    .open = gt_open,
    .close = gt_close,
    .read = gt_device_read,
    .control = gt_device_control,
};
#endif

static rt_err_t gt_probe(struct rt_i2c_client *client)
{
    rt_base_t reset, irq;
    rt_uint8_t reset_active = PIN_LOW;
    rt_uint8_t id[10], config;
    rt_uint32_t flags = RT_DEVICE_FLAG_RDONLY;
    rt_err_t ret;
#ifdef RT_USING_DM
    rt_uint8_t reset_mode, irq_mode, irq_active;

    /* Only the selected I2C controller is wired to the panel connector. */
    if ((client->client_addr != GT_ADDR_LOW && client->client_addr != GT_ADDR_HIGH) ||
        client->bus != rt_i2c_bus_device_find(BSP_GT911_BUS))
    {
        return -RT_EINVAL;
    }
    if (rt_device_find("touch"))
    {
        return -RT_EBUSY;
    }
    if (rt_pin_get_named_pin_count(&client->parent, "reset") != 1 ||
        rt_pin_get_named_pin_count(&client->parent, "irq") != 1)
    {
        return -RT_EINVAL;
    }
    reset = rt_pin_get_named_pin(&client->parent, "reset", 0, &reset_mode, &reset_active);
    irq = rt_pin_get_named_pin(&client->parent, "irq", 0, &irq_mode, &irq_active);
    /* Both lines must be driven during reset. INT uses raw address levels. */
    if (reset < 0 || irq < 0 || reset_mode != PIN_MODE_OUTPUT ||
        irq_mode != PIN_MODE_OUTPUT || irq_active != PIN_HIGH)
    {
        return -RT_EINVAL;
    }
#else
    reset = rt_pin_get(BSP_GT911_RESET);
    irq = rt_pin_get(BSP_GT911_INT);
#endif
    if (!client->bus || reset < 0 || irq < 0 || reset == irq)
    {
        return -RT_EINVAL;
    }
    gt = client;
    /* Preload both latches. Hold the selected level through RESET release,
     * then drive INT low for synchronization before returning it to input. */
    rt_pin_write(reset, reset_active);
    rt_pin_mode(reset, PIN_MODE_OUTPUT);
    rt_thread_mdelay(20);
    rt_pin_write(irq, gt->client_addr == GT_ADDR_HIGH ? PIN_HIGH : PIN_LOW);
    rt_pin_mode(irq, PIN_MODE_OUTPUT);
    rt_thread_mdelay(2);
    rt_pin_write(reset, !reset_active);
    rt_thread_mdelay(6);
    rt_pin_write(irq, PIN_LOW);
    rt_thread_mdelay(50);
    rt_pin_mode(irq, PIN_MODE_INPUT);

    /* Read ID and active coordinate limits without rewriting panel data. */
    if (gt_read(GT_PRODUCT, id, sizeof(id)) || rt_memcmp(id, "911", 3))
    {
        return -RT_EIO;
    }
    touch.info.range_x = id[6] | (id[7] << 8);
    touch.info.range_y = id[8] | (id[9] << 8);
    if (!touch.info.range_x || !touch.info.range_y)
    {
        return -RT_EINVAL;
    }
    touch.info.type = RT_TOUCH_TYPE_CAPACITANCE;
    touch.info.vendor = RT_TOUCH_VENDOR_GT;
    touch.info.point_num = 1;
    touch.config.dev_name = BSP_GT911_BUS;
#ifdef RT_TOUCH_PIN_IRQ
    touch.config.irq_pin.pin = PIN_IRQ_PIN_NONE;
#endif
    if ((rt_ubase_t)irq < AIC_GPIO_IRQ_GROUPS * AIC_GPIO_PINS_PER_GROUP &&
        gt_read(GT_MODULE_SW1, &config, 1) == RT_EOK)
    {
        /* Module_Switch1[1:0] selects rising, falling, low or high. */
        static const rt_uint8_t triggers[] = {
            PIN_IRQ_MODE_RISING,
            PIN_IRQ_MODE_FALLING,
            PIN_IRQ_MODE_LOW_LEVEL,
            PIN_IRQ_MODE_HIGH_LEVEL,
        };

        irq_pin = irq;
        irq_trigger = triggers[config & 3];
        flags |= RT_DEVICE_FLAG_INT_RX;
    }
    touch.ops = &gt_ops;
    /* The standard touch registration installs edge-only pin callbacks. */
    touch.parent.type = RT_Device_Class_Touch;
#ifdef RT_USING_DEVICE_OPS
    touch.parent.ops = &gt_device_ops;
#else
    touch.parent.open = gt_open;
    touch.parent.close = gt_close;
    touch.parent.read = gt_device_read;
    touch.parent.control = gt_device_control;
#endif
    ret = rt_device_register(&touch.parent, "touch", flags | RT_DEVICE_FLAG_STANDALONE);
#ifdef RT_USING_DM
    if (ret == RT_EOK)
    {
        touch.parent.ofw_node = client->parent.ofw_node;
        client->parent.user_data = &touch;
        rt_dm_dev_bind_fwdata(&client->parent, RT_NULL, &touch);
    }
#endif
    return ret;
}

#ifdef RT_USING_DM
static const struct rt_ofw_node_id gt_ids[] = {
    { .compatible = "goodix,gt911" },
    { /* sentinel */ },
};

static struct rt_i2c_driver gt_driver = {
    .ofw_ids = gt_ids,
    .probe = gt_probe,
};
#endif

static int gt_init(void)
{
#ifdef RT_USING_DM
    /* Probe after GPIO and the board-selected I2C buses are available. */
    return rt_i2c_driver_register(&gt_driver);
#else
    static struct rt_i2c_client client = { .client_addr = GT_ADDR_LOW };

    client.bus = rt_i2c_bus_device_find(BSP_GT911_BUS);
    return gt_probe(&client);
#endif
}
INIT_COMPONENT_EXPORT(gt_init);
