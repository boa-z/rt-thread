/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtdevice.h>
#include <drivers/mtd_nand.h>
#include <riscv_timer.h>

/* D213ECV-DEMO-V4-0 boot media. Winbond W25N01GV instruction set,
 * buffer read mode. The SPI transport and page cache have separate locks. */
#define NAND_ID          0xefaa21U
#define NAND_PAGE_SIZE   2048U
#define NAND_OOB_SIZE    64U
#define NAND_BLOCK_PAGES 64U
#define NAND_BLOCK_COUNT 1024U
#define NAND_BUSY        (1U << 0)
#define NAND_ECC_MASK    (3U << 4)
#define NAND_CORRECTED   (1U << 4)

static struct rt_spi_device flash;
static struct rt_mutex page_lock;

static rt_err_t nand_id(struct rt_mtd_nand_device *dev)
{
    const rt_uint8_t cmd[] = { 0x9f, 0 };
    rt_uint8_t id[3];

    if (rt_spi_send_then_recv(&flash, cmd, sizeof(cmd), id, sizeof(id)) != RT_EOK)
    {
        return -RT_MTD_EIO;
    }
    return (id[0] << 16) | (id[1] << 8) | id[2];
}

static rt_err_t nand_load(rt_uint32_t page)
{
    const rt_uint8_t load[] = { 0x13, 0, page >> 8, page & 0xff };
    const rt_uint8_t get_status[] = { 0x0f, 0xc0 };
    rt_uint64_t start;
    rt_uint8_t status;

    if (rt_spi_send(&flash, load, sizeof(load)) != sizeof(load))
    {
        return -RT_MTD_EIO;
    }
    start = riscv_timer_rdtime();
    do
    {
        if (rt_spi_send_then_recv(&flash, get_status, sizeof(get_status), &status, 1) != RT_EOK)
        {
            return -RT_MTD_EIO;
        }
        if (!(status & NAND_BUSY))
        {
            switch (status & NAND_ECC_MASK)
            {
            case 0:
                return RT_EOK;
            case NAND_CORRECTED:
                return -RT_MTD_EECC_CORRECT;
            default:
                return -RT_MTD_EECC;
            }
        }
    } while (riscv_timer_rdtime() - start < BSP_CLINT_FREQ / 100);
    return -RT_MTD_EBUSY;
}

static rt_err_t nand_read(struct rt_mtd_nand_device *dev, rt_off_t page,
                          rt_uint8_t *data, rt_uint32_t len, rt_uint8_t *oob, rt_uint32_t spare)
{
    const rt_uint8_t read_data[] = { 0x03, 0, 0, 0 };
    const rt_uint8_t read_oob[] = { 0x03, NAND_PAGE_SIZE >> 8, 0, 0 };
    rt_err_t ret;

    if ((rt_uint64_t)page >= NAND_BLOCK_COUNT * NAND_BLOCK_PAGES ||
        len > NAND_PAGE_SIZE || spare > NAND_OOB_SIZE || (len && !data) || (spare && !oob))
    {
        return -RT_EINVAL;
    }
    if (rt_mutex_take(&page_lock, RT_WAITING_FOREVER) != RT_EOK)
    {
        return -RT_MTD_EBUSY;
    }
    ret = nand_load(page);
    if (ret == RT_EOK || ret == -RT_MTD_EECC_CORRECT)
    {
        if ((len && rt_spi_send_then_recv(&flash, read_data, sizeof(read_data), data, len)) ||
            (spare && rt_spi_send_then_recv(&flash, read_oob, sizeof(read_oob), oob, spare)))
        {
            ret = -RT_MTD_EIO;
        }
    }
    rt_mutex_release(&page_lock);
    return ret;
}

static rt_err_t nand_check(struct rt_mtd_nand_device *dev, rt_uint32_t block)
{
    rt_uint8_t marker;
    rt_err_t ret;

    if (block >= NAND_BLOCK_COUNT)
    {
        return -RT_EINVAL;
    }
    ret = nand_read(dev, block * NAND_BLOCK_PAGES, RT_NULL, 0, &marker, 1);
    if (ret != RT_EOK && ret != -RT_MTD_EECC_CORRECT)
    {
        return ret;
    }
    return marker == 0xff ? RT_EOK : -RT_MTD_EIO;
}

/* The MTD core calls these callbacks unconditionally. */
static rt_err_t nand_no_write(struct rt_mtd_nand_device *dev, rt_off_t page,
                              const rt_uint8_t *data, rt_uint32_t len, const rt_uint8_t *oob, rt_uint32_t spare)
{
    return -RT_ENOSYS;
}

static rt_err_t nand_no_move(struct rt_mtd_nand_device *dev, rt_off_t src, rt_off_t dst)
{
    return -RT_ENOSYS;
}

static rt_err_t nand_no_erase(struct rt_mtd_nand_device *dev, rt_uint32_t block)
{
    return -RT_ENOSYS;
}

static const struct rt_mtd_nand_driver_ops nand_ops = {
    .read_id = nand_id,
    .read_page = nand_read,
    .check_block = nand_check,
    .write_page = nand_no_write,
    .move_page = nand_no_move,
    .erase_block = nand_no_erase,
    .mark_badblock = nand_no_erase,
};

static struct rt_mtd_nand_device nand = {
    .page_size = NAND_PAGE_SIZE,
    .oob_size = NAND_OOB_SIZE,
    .plane_num = 1,
    .pages_per_block = NAND_BLOCK_PAGES,
    .block_total = NAND_BLOCK_COUNT,
    .block_end = NAND_BLOCK_COUNT - 1,
    .ops = &nand_ops,
};

static int board_nand_init(void)
{
    struct rt_spi_configuration cfg = {
        .mode = RT_SPI_MODE_0 | RT_SPI_MSB,
        .data_width = 8,
        .max_hz = 12000000,
    };
    rt_err_t ret;

    ret = rt_spi_bus_attach_device(&flash, "spi00", "spi0", RT_NULL);
    if (ret != RT_EOK)
    {
        return ret;
    }
    ret = rt_spi_configure(&flash, &cfg);
    if (ret == RT_EOK && nand_id(&nand) != NAND_ID)
    {
        ret = -RT_EIO;
    }
    if (ret == RT_EOK)
    {
        ret = rt_mutex_init(&page_lock, "nand", RT_IPC_FLAG_PRIO);
        if (ret == RT_EOK)
        {
            ret = rt_mtd_nand_register_device("nand0", &nand);
            if (ret != RT_EOK)
            {
                rt_mutex_detach(&page_lock);
            }
        }
    }
    if (ret != RT_EOK)
    {
        rt_spi_bus_detach_device(&flash);
    }
    return ret;
}
INIT_DEVICE_EXPORT(board_nand_init);
