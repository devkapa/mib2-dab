/* The part of the libusb-1.0 interface that librtlsdr uses, declared anew for our own layer in usb.c (which sits on the unit's libusbdi). Not the libusb project's header. */
#ifndef DAB_LIBUSB_H
#define DAB_LIBUSB_H
#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>
#include <sys/time.h>
#define LIBUSB_CALL
#define LIBUSB_API_VERSION 0x01000100
typedef struct libusb_context libusb_context; typedef struct libusb_device libusb_device; typedef struct libusb_device_handle libusb_device_handle;
struct libusb_device_descriptor { uint8_t bLength, bDescriptorType; uint16_t bcdUSB; uint8_t bDeviceClass, bDeviceSubClass, bDeviceProtocol, bMaxPacketSize0; uint16_t idVendor, idProduct, bcdDevice; uint8_t iManufacturer, iProduct, iSerialNumber, bNumConfigurations; };
enum { LIBUSB_ERROR_IO = -1, LIBUSB_ERROR_INVALID_PARAM = -2, LIBUSB_ERROR_ACCESS = -3, LIBUSB_ERROR_NO_DEVICE = -4, LIBUSB_ERROR_NOT_FOUND = -5, LIBUSB_ERROR_BUSY = -6, LIBUSB_ERROR_TIMEOUT = -7, LIBUSB_ERROR_PIPE = -9, LIBUSB_ERROR_INTERRUPTED = -10, LIBUSB_ERROR_NO_MEM = -11 };
enum libusb_transfer_status { LIBUSB_TRANSFER_COMPLETED, LIBUSB_TRANSFER_ERROR, LIBUSB_TRANSFER_TIMED_OUT, LIBUSB_TRANSFER_CANCELLED, LIBUSB_TRANSFER_STALL, LIBUSB_TRANSFER_NO_DEVICE };
enum { LIBUSB_ENDPOINT_IN = 0x80, LIBUSB_ENDPOINT_OUT = 0, LIBUSB_REQUEST_TYPE_VENDOR = 0x40 };
struct libusb_transfer; typedef void (*libusb_transfer_cb_fn)(struct libusb_transfer *);
struct libusb_transfer { libusb_device_handle *dev_handle; uint8_t endpoint; unsigned timeout; enum libusb_transfer_status status; int length, actual_length; libusb_transfer_cb_fn callback; void *user_data; unsigned char *buffer; };
static inline void libusb_fill_bulk_transfer(struct libusb_transfer *t, libusb_device_handle *h, unsigned char ep, unsigned char *b, int n, libusb_transfer_cb_fn cb, void *u, unsigned timeout) { t->dev_handle = h; t->endpoint = ep; t->buffer = b; t->length = n; t->callback = cb; t->user_data = u; t->timeout = timeout; }
int libusb_init(libusb_context **); void libusb_exit(libusb_context *); ssize_t libusb_get_device_list(libusb_context *, libusb_device ***); void libusb_free_device_list(libusb_device **, int);
int libusb_get_device_descriptor(libusb_device *, struct libusb_device_descriptor *); int libusb_get_string_descriptor_ascii(libusb_device_handle *, uint8_t, unsigned char *, int);
int libusb_open(libusb_device *, libusb_device_handle **); void libusb_close(libusb_device_handle *); libusb_device *libusb_get_device(libusb_device_handle *); int libusb_reset_device(libusb_device_handle *);
int libusb_kernel_driver_active(libusb_device_handle *, int); int libusb_claim_interface(libusb_device_handle *, int); int libusb_release_interface(libusb_device_handle *, int);
int libusb_control_transfer(libusb_device_handle *, uint8_t, uint8_t, uint16_t, uint16_t, unsigned char *, uint16_t, unsigned); int libusb_bulk_transfer(libusb_device_handle *, unsigned char, unsigned char *, int, int *, unsigned);
struct libusb_transfer *libusb_alloc_transfer(int); void libusb_free_transfer(struct libusb_transfer *); int libusb_submit_transfer(struct libusb_transfer *); int libusb_cancel_transfer(struct libusb_transfer *);
int libusb_handle_events_timeout_completed(libusb_context *, struct timeval *, int *);
void usb_path(const char *);   /* ours: which USB host of the unit, before the first libusb_init */
#endif
