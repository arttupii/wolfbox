/* gpio.h — read a sysfs GPIO input (used for the reverse-light line).
 *
 * The reverse signal is GPIO 47, active-LOW: cardv_car_back_det() reads
 * /sys/class/gpio/gpio47/value and treats 0 as "reverse engaged". cardv exports
 * the pin and switches the camera itself; we only read the same node to overlay
 * our own UI (parklines, view state).
 */
#ifndef GPIO_H
#define GPIO_H

#define GPIO_CARBACK 47   /* reverse-light input */

/* Ensure the pin is exported as input and open its value file.
 * Returns an fd to pass to gpio_read(), or -1. */
int gpio_open_input(int gpio);

/* Current level: 0 or 1, or -1 on error. */
int gpio_read(int fd);

void gpio_close(int fd);

#endif
