/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <linux/types.h>
#include <linux/spi/spi.h>
#include <linux/spi/spidev.h>

#ifndef _QBT_HANDLER_H_
#define _QBT_HANDLER_H_

#define MAX_NAME_SIZE       32
#define QBT_SPI_READ        122

#define DEFAULT_CS_CHANGE   0
#define DEFAULT_TX_NBITS    0
#define DEFAULT_RX_NBITS    0

#define CHIP_BASE_ADDR      0x40000000
#define HWIO_SPI_SLAVE_SANITY_ADDR 0x40000400
#define CHIP_ADDR_OFFSET    0x53
#define CHIP_NUM_ADDR_READ  4
#define FPR_DIG1_BASE                 0x40000200
#define HWIO_PAD_HDRIVE_CTL_1_ADDR    (FPR_DIG1_BASE + 0x05)

#define SPI_INIT_FREQUENCY 9000000
#define BITS_PER_WORD 16
#define SPI_DEFAULT_FREQUENCY 40000000
#define SPI_DEBUG

/* Maximum SPI transfer size limit to prevent unbounded kmalloc */
#define MAX_SPI_TRANSFER_SIZE (64 * 1024)  /* 64 KB */

struct qbt_spi_info {

struct spi_device       *spi;
struct device           *dev;
u32                     spi_max_freq;
struct spi_message      spi_msg1;
struct spi_transfer     spi_xfer1;
bool                    client_init;
u8                      bits_per_word;
struct kthread_work     read_msg;
struct kthread_worker   *kreader;
struct my_spi_contoller *master;
u16                     mode;
u8                      chip_select;
struct cdev             spi_cdev;
char                    *spi_node;
struct class            *spi_class;
atomic_t	            spi_opened;
atomic_t                spi_enabled;
};

struct spi_msg {

unsigned int size;
unsigned int chip_id;
};

struct Asic8BitReadType {

uint8_t nop0 /* =0x00 */;
uint8_t nop1 /* =0x00 */;
uint8_t nop2 /* =0x00 */;
uint8_t nop3 /* =0x00 */;
uint8_t DataSize /* =0x02 */;
uint8_t Opcode /* =0x83 */;
uint8_t NoTrailingBytes /*=0x01*/;
uint8_t dummy1 /*=0x00*/;
uint8_t AddressByte2;
uint8_t AddressByte3;
uint8_t AddressByte0;
uint8_t AddressByte1;
uint8_t dummy3 /* =0x00 */;
uint8_t dummy2 /* =0x00 */;
uint8_t dummy5 /* =0x00 */;
uint8_t dummy4 /* =0x00 */;
uint8_t dummy7 /* =0x00 */;
uint8_t dummy6 /* =0x00 */;
uint8_t Data /* =0x00 */;
uint8_t dummy8 /* =0x00 */;
};

struct Asic32BitReadStruct {

uint8_t nop0 /* =0x00 */;
uint8_t nop1 /* =0x00 */;
uint8_t nop2 /* =0x00 */;
uint8_t nop3 /* =0x00 */;
uint8_t DataSize /*=0x84*/;
uint8_t Opcode /* =0x0 */;
uint8_t NoTrailingBytes /* =0x0 */;
uint8_t dummy1 /*=0x00*/;
uint8_t AddressByte2;
uint8_t AddressByte3;
uint8_t AddressByte0;
uint8_t AddressByte1;
uint8_t dummy2 /* =0x00 */;
uint8_t dummy3 /* =0x00 */;
uint8_t dummy4 /* =0x00 */;
uint8_t dummy5 /* =0x00 */;
uint8_t dataByte2;
uint8_t dataByte3;
uint8_t dataByte0;
uint8_t dataByte1;
};

/* Minimal RW payload for QBT_SPI_RW: userspace provides only length and a single buffer pointer.
 * Kernel will:
 *  - copy TX data from this buffer,
 *  - perform full-duplex SPI transfer with default driver settings,
 *  - copy RX data back into the same buffer.
 */

struct SpiRWDuplex {

uint32_t len;
void  *address;
};

struct SpiTransfer {

uint32_t        len;
uint64_t        rx_buf;
uint64_t        tx_buf;
uint8_t         pad;
};

#endif /* _QBT_HANDLER_H_ */
