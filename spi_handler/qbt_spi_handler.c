// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

/**
 * Implemented a SPI-only driver that removes QBT/touch/interrupt logic,
 * adds a dedicated spi_probe initializer,
 * spi_init entry point, and exposes a character device with ioctl APIs.
 */

#define pr_fmt(fmt) "qbt_spi:%s: " fmt, __func__

#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/types.h>
#include <linux/of.h>
#include <linux/delay.h>
#include "qbt_spi_handler.h"


/* Logging helpers */
#define qbt_debug(fmt, ...)  pr_debug(fmt, ##__VA_ARGS__)
#define qbt_info(fmt, ...)   pr_info(fmt, ##__VA_ARGS__)
#define qbt_warn(fmt, ...)   pr_warn(fmt, ##__VA_ARGS__)
#define qbt_err(fmt, ...)    pr_err(fmt, ##__VA_ARGS__)

/* Device naming */
#define QBT_SPI_DEV        "qbt_spi"

/* IOCTL command extensions (in addition to QBT_SPI_READ from header) */

#ifndef QBT_SPI_READ_WRITE_DUPLEX
#define QBT_SPI_READ_WRITE_DUPLEX 127
#endif

/* Forward declarations */
static int st_fp_spi_probe(struct spi_device *spi);
static void st_fp_spi_remove(struct spi_device *spi);

/* Character device operations */
static int fp_spi_open(struct inode *inode, struct file *file)
{
	int rc = 0;
	struct qbt_spi_info *spidrvdata = NULL;

	if (!inode || !inode->i_cdev || !file) {
		qbt_err("NULL pointer passed\n");
		return -EINVAL;
	}

	spidrvdata = container_of(inode->i_cdev, struct qbt_spi_info, spi_cdev);
	file->private_data = spidrvdata;

	/* Disallow concurrent opens */
	if (!atomic_dec_and_test(&spidrvdata->spi_opened)) {
		atomic_inc(&spidrvdata->spi_opened);
		rc = -EBUSY;
	}

	qbt_info("Open rc=%d spi_opened=%d\n", rc, atomic_read(&spidrvdata->spi_opened));
	return rc;
}

static int fp_spi_release(struct inode *inode, struct file *file)
{
	struct qbt_spi_info *spidrvdata;

	if (!file || !file->private_data || !inode) {
		qbt_err("NULL pointer passed\n");
		return -EINVAL;
	}

	spidrvdata = file->private_data;
	atomic_inc(&spidrvdata->spi_opened);
	qbt_info("Release spi_opened=%d\n", atomic_read(&spidrvdata->spi_opened));
	return 0;
}

static void m0_sanity_check(struct qbt_spi_info *qbt_spi_drvdata)
{
	struct spi_transfer *xfer;
	u8 *tx_buf;
	u8 *data;

	struct Asic32BitReadStruct asicTypeRead32bit;

	tx_buf = kmalloc(sizeof(asicTypeRead32bit), GFP_KERNEL);
	data =   kmalloc(sizeof(asicTypeRead32bit), GFP_KERNEL);
	memset(tx_buf, 0, sizeof(asicTypeRead32bit));
	memset(data, 0, sizeof(asicTypeRead32bit));

	asicTypeRead32bit.nop0    = 0x00;
	asicTypeRead32bit.nop1    = 0x00;
	asicTypeRead32bit.nop2    = 0x00;
	asicTypeRead32bit.nop3    = 0x00;
	asicTypeRead32bit.Opcode  = 0x83;
	asicTypeRead32bit.DataSize     = 0x00;
	asicTypeRead32bit.dummy1       = 0x00;
	asicTypeRead32bit.NoTrailingBytes  = 0x00;
	asicTypeRead32bit.AddressByte0     = 0xFF;
	asicTypeRead32bit.AddressByte1     = 0xFF;
	asicTypeRead32bit.AddressByte2     = 0xFF;
	asicTypeRead32bit.AddressByte3     = 0xFF;
	asicTypeRead32bit.dummy2           = 0x00;
	asicTypeRead32bit.dummy3           = 0x00;
	asicTypeRead32bit.dummy4           = 0x00;
	asicTypeRead32bit.dummy5           = 0x00;
	asicTypeRead32bit.dataByte0        = 0x0;
	asicTypeRead32bit.dataByte1        = 0x0;
	asicTypeRead32bit.dataByte2        = 0x0;
	asicTypeRead32bit.dataByte3        = 0x0;

	uint32_t Address = HWIO_SPI_SLAVE_SANITY_ADDR;

	asicTypeRead32bit.AddressByte0 = 0xFF & Address;
	asicTypeRead32bit.AddressByte1 = 0xFF & (Address >> 8);
	asicTypeRead32bit.AddressByte2 = 0xFF & (Address >> 16);
	asicTypeRead32bit.AddressByte3 = 0xFF & (Address >> 24);

	qbt_info("Sanity address0 0x%x", asicTypeRead32bit.AddressByte0);
	qbt_info("Sanity address1 0x%x", asicTypeRead32bit.AddressByte1);
	qbt_info("Sanity address2 0x%x", asicTypeRead32bit.AddressByte2);
	qbt_info("Sanity address3 0x%x", asicTypeRead32bit.AddressByte3);

	memcpy(tx_buf, &asicTypeRead32bit, sizeof(asicTypeRead32bit)); // was rx_buf
	memcpy(data, &asicTypeRead32bit, sizeof(asicTypeRead32bit));
	xfer = &qbt_spi_drvdata->spi_xfer1;
	xfer->tx_buf = tx_buf;
	xfer->rx_buf = data;
	xfer->speed_hz = SPI_INIT_FREQUENCY;
	xfer->bits_per_word = BITS_PER_WORD;
	xfer->cs_change = DEFAULT_CS_CHANGE;
	xfer->tx_nbits = DEFAULT_TX_NBITS;
	xfer->rx_nbits = DEFAULT_RX_NBITS;
	xfer->len = sizeof(asicTypeRead32bit);

	int ret = spi_sync(qbt_spi_drvdata->spi, &qbt_spi_drvdata->spi_msg1);

	struct Asic32BitReadStruct  *asicTypeRead = (struct Asic32BitReadStruct *)xfer->rx_buf;
	uint32_t value = asicTypeRead->dataByte0;

	value |= ((int)asicTypeRead->dataByte1 << 8);
	value |= ((int)asicTypeRead->dataByte2 << 16);
	value |= ((int)asicTypeRead->dataByte3 << 24);

#ifdef SPI_DEBUG
	qbt_info("M0 sanity ret %d, 0x%x", ret, value);
	qbt_info("M0 sanity AddressByte0 0x%x", asicTypeRead->dataByte0);
	qbt_info("M0 sanity AddressByte1 0x%x", asicTypeRead->dataByte1);
	qbt_info("M0 sanity AddressByte2 0x%x", asicTypeRead->dataByte2);
	qbt_info("M0 sanity AddressByte3 0x%x", asicTypeRead->dataByte3);
#endif
	kfree(tx_buf);
	kfree(data);
}


/* Internal helpers to frame and perform SPI transactions */
static int read_chip_id(struct qbt_spi_info *qbt_spi_drvdata, unsigned int *chip_id)
{
	int ret = 0;
	u8 *rx_buf, *tx_buf;
	struct spi_transfer *xfer;
	struct Asic8BitReadType asic8BitBuffer = {0};

	/* Default values (from NTZ reference) */
	asic8BitBuffer.nop0            = 0x00;
	asic8BitBuffer.nop1            = 0x00;
	asic8BitBuffer.nop2            = 0x00;
	asic8BitBuffer.nop3            = 0x00;
	asic8BitBuffer.Opcode          = 0x83;
	asic8BitBuffer.DataSize        = 0x02;
	asic8BitBuffer.dummy1          = 0x00;
	asic8BitBuffer.NoTrailingBytes = 0x01 + 0x02;
	asic8BitBuffer.AddressByte0    = 0xFF;
	asic8BitBuffer.AddressByte1    = 0xFF;
	asic8BitBuffer.AddressByte2    = 0xFF;
	asic8BitBuffer.AddressByte3    = 0xFF;
	asic8BitBuffer.dummy2 = 0x00;
	asic8BitBuffer.dummy3 = 0x00;
	asic8BitBuffer.dummy4 = 0x00;
	asic8BitBuffer.dummy5 = 0x00;
	asic8BitBuffer.dummy6 = 0x00;
	asic8BitBuffer.dummy7 = 0x00;
	asic8BitBuffer.dummy8 = 0x00;
	asic8BitBuffer.Data   = 0x00;

	rx_buf = kmalloc(sizeof(struct Asic8BitReadType), GFP_KERNEL);
	tx_buf = kmalloc(sizeof(struct Asic8BitReadType), GFP_KERNEL);
	if (!rx_buf || !tx_buf) {
		ret = -ENOMEM;
		goto out_free;
	}
	memset(rx_buf, 0, sizeof(struct Asic8BitReadType));
	memset(tx_buf, 0, sizeof(struct Asic8BitReadType));

	for (int i = 0; i < CHIP_NUM_ADDR_READ; i++) {
		uint32_t Address = CHIP_BASE_ADDR + CHIP_ADDR_OFFSET + i;

		asic8BitBuffer.AddressByte0 = 0xFF & Address;
		asic8BitBuffer.AddressByte1 = 0xFF & (Address >> 8);
		asic8BitBuffer.AddressByte2 = 0xFF & (Address >> 16);
		asic8BitBuffer.AddressByte3 = 0xFF & (Address >> 24);

		memcpy(rx_buf, &asic8BitBuffer, sizeof(struct Asic8BitReadType));
		memcpy(tx_buf, &asic8BitBuffer, sizeof(struct Asic8BitReadType));

		xfer = &qbt_spi_drvdata->spi_xfer1;
		xfer->tx_buf = tx_buf;
		xfer->rx_buf = rx_buf;
		xfer->speed_hz = SPI_INIT_FREQUENCY;
		xfer->bits_per_word = BITS_PER_WORD;
		xfer->cs_change = DEFAULT_CS_CHANGE;
		xfer->tx_nbits =  DEFAULT_TX_NBITS;
		xfer->rx_nbits =  DEFAULT_RX_NBITS;
		xfer->len = sizeof(struct Asic8BitReadType);
#ifdef SPI_DEBUG
			struct Asic8BitReadType *asic8BitBuffer1 =
				(struct Asic8BitReadType *)xfer->rx_buf;
			qbt_info("## AddressByte0 0x%x", asic8BitBuffer1->AddressByte0);
			qbt_info("## AddressByte1 0x%x", asic8BitBuffer1->AddressByte1);
			qbt_info("## AddressByte2 0x%x", asic8BitBuffer1->AddressByte2);
			qbt_info("## AddressByte3 0x%x", asic8BitBuffer1->AddressByte3);
			qbt_info("## Data 0x%x", asic8BitBuffer1->Data);
#endif


		ret = spi_sync(qbt_spi_drvdata->spi, &qbt_spi_drvdata->spi_msg1);

		if (ret == 0) {
			struct Asic8BitReadType *r =
				(struct Asic8BitReadType *)xfer->rx_buf;
			*chip_id |= ((0xFF & r->Data) << (8 * i));
#ifdef SPI_DEBUG
			struct Asic8BitReadType *asic8BitBuffer2 =
				(struct Asic8BitReadType *)xfer->rx_buf;
			qbt_info("## AddressByte0 0x%x", asic8BitBuffer2->AddressByte0);
			qbt_info("## AddressByte1 0x%x", asic8BitBuffer2->AddressByte1);
			qbt_info("## AddressByte2 0x%x", asic8BitBuffer2->AddressByte2);
			qbt_info("## AddressByte3 0x%x", asic8BitBuffer2->AddressByte3);
			qbt_info("## Data 0x%x", asic8BitBuffer2->Data);
#endif

		} else {
			qbt_err("spi_sync failed %d\n", ret);
			break;
		}
	}
	qbt_info("chipId %#x", *chip_id);

out_free:
	kfree(rx_buf);
	kfree(tx_buf);
	return ret;
}

static int spi_read_write_standard(struct qbt_spi_info *qbt_spi_drvdata,
				 struct spi_ioc_transfer __user *user_rw)
{
	int ret = 0;
	struct spi_ioc_transfer krw;
	u8 *rx_buf = NULL, *tx_buf = NULL;
	struct spi_transfer *xfer;

	if (!user_rw)
		return -EINVAL;

	/* Copy duplex request from userspace */
	if (copy_from_user(&krw, (void __user *)user_rw, sizeof(krw)) != 0)
		return -EFAULT;

	/* Validate payload */
	if (krw.len == 0 || !krw.tx_buf || !krw.rx_buf)
		return -EINVAL;

	/* SECURITY FIX: Enforce maximum transfer size limit to prevent unbounded kmalloc */
	if (krw.len > MAX_SPI_TRANSFER_SIZE) {
		qbt_err("Size %u exceeds max allowed %u\n", krw.len, MAX_SPI_TRANSFER_SIZE);
		return -EINVAL;
	}

	/* Allocate kernel buffers */
	tx_buf = kmalloc(krw.len, GFP_KERNEL);
	rx_buf = kmalloc(krw.len, GFP_KERNEL);
	memset(rx_buf, 0, krw.len);
	if (!tx_buf || !rx_buf) {
		ret = -ENOMEM;
		goto out_free_duplex;
	}

	/* Copy TX payload from userspace */
	if (copy_from_user(tx_buf, (void __user *)krw.tx_buf, krw.len) != 0) {
		ret = -EFAULT;
		goto out_free_duplex;
	}

	/* Prepare SPI transfer */
	xfer = &qbt_spi_drvdata->spi_xfer1;
	xfer->tx_buf = tx_buf;
	xfer->rx_buf = rx_buf;
	xfer->speed_hz = qbt_spi_drvdata->spi->max_speed_hz;
	xfer->bits_per_word = qbt_spi_drvdata->bits_per_word;
	xfer->cs_change = DEFAULT_CS_CHANGE; // 0;
	xfer->tx_nbits = DEFAULT_TX_NBITS;//0;
	xfer->rx_nbits = DEFAULT_RX_NBITS; //0
	xfer->len = krw.len;

	/* Perform full-duplex transfer */
	ret = spi_sync(qbt_spi_drvdata->spi, &qbt_spi_drvdata->spi_msg1);
	if (ret) {
		qbt_err("spi_sync failed %d\n", ret);
		goto out_free_duplex;
	}

	/* Copy RX result back to the same userspace buffer */
	if (copy_to_user((void __user *)krw.rx_buf, rx_buf, krw.len) != 0) {
		ret = -EFAULT;
		goto out_free_duplex;
	}

out_free_duplex:
	kfree(rx_buf);
	kfree(tx_buf);
	return ret;
}

static int spi_read_write_duplex(struct qbt_spi_info *qbt_spi_drvdata,
				 struct SpiRWDuplex __user *user_rw)
{
	int ret = 0;
	struct SpiRWDuplex krw;
	u8 *rx_buf = NULL, *tx_buf = NULL;
	struct spi_transfer *xfer;

	if (!user_rw)
		return -EINVAL;

	/* Copy duplex request from userspace */
	if (copy_from_user(&krw, (void __user *)user_rw, sizeof(krw)) != 0)
		return -EFAULT;

	/* Validate payload */
	if (krw.len == 0 || !krw.address)
		return -EINVAL;

	/* SECURITY FIX: Enforce maximum transfer size limit to prevent unbounded kmalloc */
	if (krw.len > MAX_SPI_TRANSFER_SIZE) {
		qbt_err("Size %u exceeds max allowed %u\n", krw.len, MAX_SPI_TRANSFER_SIZE);
		return -EINVAL;
	}

	/* Allocate kernel buffers */
	tx_buf = kmalloc(krw.len, GFP_KERNEL);
	rx_buf = kmalloc(krw.len, GFP_KERNEL);
	memset(rx_buf, 0, krw.len);
	if (!tx_buf || !rx_buf) {
		ret = -ENOMEM;
		goto out_free_duplex;
	}

	/* Copy TX payload from userspace */
	if (copy_from_user(tx_buf, (void __user *)krw.address, krw.len) != 0) {
		ret = -EFAULT;
		goto out_free_duplex;
	}

	/* Prepare SPI transfer */
	xfer = &qbt_spi_drvdata->spi_xfer1;
	xfer->tx_buf = tx_buf;
	xfer->rx_buf = rx_buf;
	xfer->speed_hz = qbt_spi_drvdata->spi->max_speed_hz;
	xfer->bits_per_word = qbt_spi_drvdata->bits_per_word;
	xfer->cs_change =  DEFAULT_CS_CHANGE;
	xfer->tx_nbits  =  DEFAULT_TX_NBITS;
	xfer->rx_nbits  =  DEFAULT_RX_NBITS;
	xfer->len = krw.len;

	/* Perform full-duplex transfer */
	ret = spi_sync(qbt_spi_drvdata->spi, &qbt_spi_drvdata->spi_msg1);
	if (ret) {
		qbt_err("spi_sync failed %d\n", ret);
		goto out_free_duplex;
	}

	/* Copy RX result back to the same userspace buffer */
	if (copy_to_user((void __user *)krw.address, rx_buf, krw.len) != 0) {
		ret = -EFAULT;
		goto out_free_duplex;
	}

out_free_duplex:
	kfree(rx_buf);
	kfree(tx_buf);
	return ret;
}

/* read() implements chip-id fetch via SPI */
static ssize_t fp_spi_read(struct file *filp, char __user *ubuf, size_t cnt, loff_t *ppos)
{
	struct spi_msg msg;
	struct qbt_spi_info *spidrvdata;
	int rc = 0;

	memset(&msg, 0, sizeof(msg));
	if (!filp || !filp->private_data || !ubuf)
		return -EINVAL;

	spidrvdata = filp->private_data;

	if (cnt != sizeof(msg))
		return -EINVAL;

	rc = read_chip_id(spidrvdata, &msg.chip_id);
	if (rc == 0) {
		msg.size = sizeof(msg.chip_id);
		if (copy_to_user(ubuf, &msg, sizeof(msg)) != 0)
			return -EFAULT;
	}
	return rc;
}

static __poll_t fp_spi_poll(struct file *filp, struct poll_table_struct *wait)
{
	/* No pollable events in SPI-only driver */
	return 0;
}

/* ioctl interface */
static long fp_spi_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct qbt_spi_info *spidrvdata;
	int ret = 0;

	if (!file || !file->private_data)
		return -EINVAL;

	spidrvdata = file->private_data;

	switch (cmd) {
	case QBT_SPI_READ: {
		struct spi_msg kmsg;

		ret = read_chip_id(spidrvdata, &kmsg.chip_id);
		if (ret == 0) {
			kmsg.size = sizeof(kmsg.chip_id);
			if (copy_to_user((struct spi_msg __user *)arg, &kmsg, sizeof(kmsg)) != 0)
				ret = -EFAULT;
		}
		break;
	}
	case QBT_SPI_READ_WRITE_DUPLEX: {
		/* arg is (struct SpiRWDuplex __user *) */
		ret = spi_read_write_duplex(spidrvdata, (struct SpiRWDuplex __user *)arg);
		break;
	}
	case SPI_IOC_WR_MODE: {
		if (copy_from_user(&spidrvdata->spi->mode, (void __user *)arg, sizeof(u8)))
			return -EFAULT;
		return spi_setup(spidrvdata->spi);
	}
	case SPI_IOC_WR_MAX_SPEED_HZ: {
		if (copy_from_user(&spidrvdata->spi->max_speed_hz, (void __user *)arg, sizeof(u32)))
			return -EFAULT;
		return spi_setup(spidrvdata->spi);
	}
	case SPI_IOC_WR_BITS_PER_WORD: {
		if (copy_from_user(&spidrvdata->spi->bits_per_word, (void __user *)arg, sizeof(u8)))
			return -EFAULT;
		return spi_setup(spidrvdata->spi);
	}
	case SPI_IOC_MESSAGE(1):  // Single transfer
	{
		spi_read_write_standard(spidrvdata, (struct spi_ioc_transfer __user *)arg);
		break;
	}
	case SPI_IOC_RD_MODE: {

		u8 mode = spidrvdata->spi->mode;

		if (copy_to_user((void __user *)arg, &mode, sizeof(mode)))
			return -EFAULT;
		break;
	}
	default:
		ret = -ENOIOCTLCMD;
		break;
	}

	return ret;
}

static const struct file_operations spi_fops = {
	.owner          = THIS_MODULE,
	.unlocked_ioctl = fp_spi_ioctl,
	.open           = fp_spi_open,
	.release        = fp_spi_release,
	.read           = fp_spi_read,
	.poll           = fp_spi_poll
};

/* Character device registration */
static int spi_chrdev_register(struct qbt_spi_info *spi_drv_data)
{
	dev_t dev_no, major_no;
	int ret = 0;
	size_t node_size;
	const char *node_name = QBT_SPI_DEV;
	struct device *device;

	node_size = strlen(node_name) + 1;

	spi_drv_data->spi_node = devm_kzalloc(spi_drv_data->dev, node_size, GFP_KERNEL);
	if (!spi_drv_data->spi_node)
		return -ENOMEM;

	strscpy(spi_drv_data->spi_node, node_name, node_size);

	ret = alloc_chrdev_region(&dev_no, 0, 1, spi_drv_data->spi_node);
	if (ret) {
		qbt_err("alloc_chrdev_region failed %d\n", ret);
		return ret;
	}
	major_no = MAJOR(dev_no);
	qbt_info("chrdev registered: dev_no=0x%x major_no=0x%x\n", dev_no, major_no);

	cdev_init(&spi_drv_data->spi_cdev, &spi_fops);
	spi_drv_data->spi_cdev.owner = THIS_MODULE;

	ret = cdev_add(&spi_drv_data->spi_cdev, MKDEV(major_no, 0), 1);
	if (ret) {
		qbt_err("cdev_add failed %d\n", ret);
		goto err_cdev_add;
	}

	spi_drv_data->spi_class = class_create(spi_drv_data->spi_node);
	if (IS_ERR(spi_drv_data->spi_class)) {
		ret = PTR_ERR(spi_drv_data->spi_class);
		qbt_err("class_create failed %d\n", ret);
		goto err_class_create;
	}

	device = device_create(spi_drv_data->spi_class, NULL, spi_drv_data->spi_cdev.dev,
			       spi_drv_data, "%s", spi_drv_data->spi_node);
	if (IS_ERR(device)) {
		ret = PTR_ERR(device);
		qbt_err("device_create failed %d\n", ret);
		goto err_dev_create;
	}

	return 0;

err_dev_create:
	class_destroy(spi_drv_data->spi_class);
err_class_create:
	cdev_del(&spi_drv_data->spi_cdev);
err_cdev_add:
	unregister_chrdev_region(spi_drv_data->spi_cdev.dev, 1);
	return ret;
}

static void spi_chrdev_unregister(struct qbt_spi_info *spidrvdata)
{
	device_destroy(spidrvdata->spi_class, spidrvdata->spi_cdev.dev);
	class_destroy(spidrvdata->spi_class);
	cdev_del(&spidrvdata->spi_cdev);
	unregister_chrdev_region(spidrvdata->spi_cdev.dev, 1);
}

/* SPI probe/remove */
static int st_fp_spi_probe(struct spi_device *spi)
{
	int ret = 0;
	struct qbt_spi_info *qbt_spi_drvdata = NULL;
	struct device *dev = &spi->dev;
	struct device_node *node;

	qbt_info("SPI Device probed\n");

	/* Configure default SPI parameters */
	spi->mode = SPI_MODE_0;
	spi->bits_per_word = BITS_PER_WORD;
	spi->max_speed_hz = SPI_DEFAULT_FREQUENCY;

	ret = spi_setup(spi);
	if (ret < 0) {
		qbt_err("spi_setup failed %d\n", ret);
		return ret;
	}

	qbt_spi_drvdata = devm_kzalloc(dev, sizeof(*qbt_spi_drvdata), GFP_KERNEL);
	if (!qbt_spi_drvdata)
		return -ENOMEM;

	qbt_spi_drvdata->spi = spi;
	qbt_spi_drvdata->dev = dev;
	qbt_spi_drvdata->bits_per_word = spi->bits_per_word;

	node = spi->dev.of_node;
	if (node && of_property_read_u32(node, "spi-max-frequency",
			&qbt_spi_drvdata->spi_max_freq) == 0) {
		spi->max_speed_hz = qbt_spi_drvdata->spi_max_freq;
		(void)spi_setup(spi);
	} else {
		qbt_spi_drvdata->spi_max_freq = spi->max_speed_hz;
	}

	/* Init message and transfer objects once for reuse */
	spi_message_init(&qbt_spi_drvdata->spi_msg1);
	spi_message_add_tail(&qbt_spi_drvdata->spi_xfer1, &qbt_spi_drvdata->spi_msg1);

	atomic_set(&qbt_spi_drvdata->spi_opened, 1);
	atomic_set(&qbt_spi_drvdata->spi_enabled, 0);

	/* Register character device for ioctl/read APIs */
	ret = spi_chrdev_register(qbt_spi_drvdata);
	if (ret < 0) {
		qbt_err("chrdev register failed %d\n", ret);
		return ret;
	}

	/* Store driver data */
	spi_set_drvdata(spi, qbt_spi_drvdata);

	m0_sanity_check(qbt_spi_drvdata);
	qbt_info("SPI probe successful\n");
	return 0;
}


static void st_fp_spi_remove(struct spi_device *spi)
{
	struct qbt_spi_info *qbt_spi_drvdata = spi_get_drvdata(spi);

	qbt_info("SPI device removed\n");

	if (qbt_spi_drvdata)
		spi_chrdev_unregister(qbt_spi_drvdata);
}

/* OF match table for this SPI device */
static const struct of_device_id fp_of_match_table[] = {
	{ .compatible = "qcom,qbt-spi" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, fp_of_match_table);

/* spi_probe wrapper per requirement */
static int spi_probe(struct spi_device *spi)
{
	return st_fp_spi_probe(spi);
}

/* SPI driver registration */
static struct spi_driver fp_spi_driver = {
	.probe  = spi_probe,
	.remove = st_fp_spi_remove,
	.driver = {
		.name           = "qbt-spi",
		.of_match_table = fp_of_match_table,
		.owner          = THIS_MODULE,
	},
};

/* Module init/exit with explicit spi_init/spi_exit APIs */
static int __init spi_init(void)
{
	qbt_info("SPI init\n");
	return spi_register_driver(&fp_spi_driver);
}

static void __exit spi_exit(void)
{
	qbt_info("SPI exit\n");
	spi_unregister_driver(&fp_spi_driver);
}

module_init(spi_init);
module_exit(spi_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("SPI-only driver for fingerprint interface (char device + ioctl)");
