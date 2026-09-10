SPI-only Fingerprint Driver API Documentation

Overview
- This driver provides a SPI-only kernel module to interact with a fingerprint ASIC over the SPI bus.
- It removes QBT platform, touch handling, and GPIO/interrupt logic. It exposes a single character device /dev/qbt_spi with ioctl/read APIs for SPI operations.
- Device tree compatible string: "qcom,qbt-spidev".

Device Node
- /dev/qbt_spi
  - Created by the driver via class_create/device_create when the SPI device is probed.

Kernel Module Lifecycle APIs
- int spi_init(void)
  - Purpose: Module initialization entry point. Registers the SPI driver with the kernel (spi_register_driver).
  - Arguments: None.
  - Returns: 0 on success, negative errno on failure.

- void spi_exit(void)
  - Purpose: Module cleanup entry point. Unregisters the SPI driver (spi_unregister_driver).
  - Arguments: None.
  - Returns: None.

SPI Driver Probe/Remove
- int spi_probe(struct spi_device *spi)
  - Purpose: Wrapper that delegates to st_fp_spi_probe for initialization, per requirement "Make a spi_probe api to initialize".
  - Arguments:
    - spi: pointer to the SPI device.
  - Returns: 0 on success, negative errno on failure.

- int st_fp_spi_probe(struct spi_device *spi)
  - Purpose: Core probe routine that sets up the SPI device and registers the character device.
  - Behavior:
    - Configures default SPI parameters: mode=SPI_MODE_0, bits_per_word=16, max_speed_hz=40 MHz.
    - Calls spi_setup(spi).
    - Allocates and initializes qbt_spi_info driver context (spi, dev, bits_per_word, spi_message/spi_transfer).
    - Reads device tree property "spi-max-frequency" if available and updates spi->max_speed_hz.
    - Registers character device and creates /dev/qbt_spi.
    - Stores driver data via spi_set_drvdata(spi, qbt_spi_drvdata).
  - Arguments:
    - spi: pointer to the SPI device.
  - Returns: 0 on success, negative errno on failure.

- void st_fp_spi_remove(struct spi_device *spi)
  - Purpose: Cleanup routine when the SPI device is removed.
  - Behavior:
    - Unregisters character device and destroys class/device nodes.
  - Arguments:
    - spi: pointer to the SPI device.
  - Returns: None.

Character Device APIs (file_operations)
- int fp_spi_open(struct inode *inode, struct file *file)
  - Purpose: Called when user space opens /dev/qbt_spi.
  - Behavior:
    - Sets file->private_data to qbt_spi_info.
    - Disallows concurrent opens using atomic spi_opened guard.
  - Returns: 0 on success, -EBUSY if already opened, -EINVAL on bad arguments.

- int fp_spi_release(struct inode *inode, struct file *file)
  - Purpose: Called when user space closes /dev/qbt_spi.
  - Behavior:
    - Increments atomic spi_opened to allow re-open.
  - Returns: 0 on success, -EINVAL on bad arguments.

- ssize_t fp_spi_read(struct file *filp, char __user *ubuf, size_t cnt, loff_t *ppos)
  - Purpose: Reads fingerprint chip ID via a predefined SPI sequence and returns a struct spi_msg to user space.
  - Behavior:
    - Requires cnt == sizeof(struct spi_msg).
    - Populates spi_msg.chip_id using read_chip_id(), sets spi_msg.size = sizeof(chip_id), and copy_to_user.
  - Returns: 0 on success, negative errno on failure (e.g., -EINVAL, -EFAULT).

- __poll_t fp_spi_poll(struct file *filp, struct poll_table_struct *wait)
  - Purpose: Poll support stub. No pollable events; returns 0.
  - Returns: 0.

- long fp_spi_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
  - Purpose: IOCTL interface for SPI operations and configuration.
  - Supported Commands:
    - QBT_SPI_READ (122)
      - Arg: (struct spi_msg __user *) pointer to a user-space struct spi_msg.
      - Behavior: Reads chip ID via SPI and fills spi_msg { size, chip_id }.
      - Returns: 0 on success, negative errno on failure.
    - QBT_SPI_RW (123)
      - Arg: (struct SpiRW __user *) pointer containing transfer length and a single user buffer address.
      - Behavior: Performs full-duplex SPI transfer using the same buffer for TX and RX. The driver copies TX data from the buffer, executes spi_sync with current controller settings, and copies RX data back into the same buffer.
      - Returns: 0 on success, negative errno on failure.
    - QBT_SPI_SET_SPEED (124)
      - Arg: (u32 __user *) desired SPI speed_hz (max_speed_hz).
      - Behavior: Sets spi->max_speed_hz and calls spi_setup.
      - Returns: 0 on success, negative errno on failure.
    - QBT_SPI_SET_MODE (125)
      - Arg: (u16 __user *) desired SPI mode (e.g., SPI_MODE_0..SPI_MODE_3).
      - Behavior: Sets spi->mode and calls spi_setup.
      - Returns: 0 on success, negative errno on failure.
    - QBT_SPI_SET_BITS (126)
      - Arg: (u8 __user *) desired bits_per_word (e.g., 8 or 16).
      - Behavior: Updates driver-local bits_per_word and spi->bits_per_word, then spi_setup.
      - Returns: 0 on success, negative errno on failure.
  - Returns: 0 or negative errno.

Internal Helper APIs
- int read_chip_id(struct qbt_spi_info *qbt_spi_drvdata, int *chip_id)
  - Purpose: Reads a multi-byte chip ID using an ASIC 8-bit read framing, iterating CHIP_NUM_ADDR_READ addresses.
  - Behavior:
    - Frames an Asic8BitReadType with read opcode (0x83) and address bytes.
    - Uses spi_message/spi_transfer and spi_sync to perform the transfer.
    - Aggregates result bytes into chip_id.
  - Arguments:
    - qbt_spi_drvdata: driver context.
    - chip_id: pointer to int where the ID will be aggregated.
  - Returns: 0 on success, negative errno on failure.

- int spi_read_write_simple(struct qbt_spi_info *qbt_spi_drvdata, struct SpiRW __user *user_rw)
  - Purpose: Full-duplex SPI transaction with minimal userspace payload (len + buffer pointer).
  - Behavior:
    - Copies a SpiRW { len, buf } from user space.
    - Allocates kernel buffers (tx_buf, rx_buf) of length len.
    - Copies TX data from user buffer, executes spi_sync with current controller settings, and copies RX data back into the same user buffer.
  - Arguments:
    - qbt_spi_drvdata: driver context.
    - user_rw: user-space pointer to SpiRW payload.
  - Returns: 0 on success, negative errno on failure.

Data Structures (User Space Facing)
- struct spi_msg
  - int size;     // number of bytes valid in chip_id (sizeof(int))
  - int chip_id;  // aggregated chip ID read via SPI

- struct SpiRW
  - uint32_t len;            // number of bytes to transfer
  - uint64_t buf;            // user-space pointer to a single buffer (TX in, RX out)

Notes:
- Concurrency: The device disallows concurrent opens using atomic spi_opened. Open will return -EBUSY if already opened.
- Framing: QBT_SPI_RW transfers exactly 'len' bytes as provided by userspace using the current SPI controller settings. Some internal helper paths may use ASIC-specific framing as needed.
- DT: If "spi-max-frequency" is provided in the device tree node, the driver uses it; otherwise defaults to 40 MHz.
- Include paths: Any VSCode intellisense "cannot open linux headers" messages on Windows are unrelated to actual kernel cross-compilation. Build this in your kernel environment with proper headers.

Example User-space Usage (C ioctl example)

/*
Build:
  gcc -O2 -Wall -Wextra -std=c11 -o qbt_spi_demo qbt_spi_demo.c/

Run:
  sudo ./qbt_spi_demo

Notes:
  - Ensure /dev/qbt_spi exists and you have permission.
  - SPI_MODE_0 comes from linux/spi/spidev.h in userspace.
*/


