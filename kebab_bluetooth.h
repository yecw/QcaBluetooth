/* Native board Bluetooth transport. No userspace wire ABI or fake service. */
#ifndef KEBAB_BLUETOOTH_H
#define KEBAB_BLUETOOTH_H
#ifdef __cplusplus
extern "C" {
#endif
void kebab_bluetooth_hardware_report(void);
void kebab_bluetooth_power_report(void);
void kebab_bluetooth_clock_prepare(void);
void kebab_bluetooth_uart_loopback(void);
#ifdef __cplusplus
}
#endif
#endif
