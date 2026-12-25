# Ovladač vstupního modulu v11

`input_module.c/.h` — kostra podle `../FIRMWARE.md`, nezávislá na HAL (sběrnici dodává volající přes `im_bus_t`).
**Stav: přeloženo (arm-none-eabi-gcc 13.3, -Wall -Wextra -Werror), na hardwaru ani testem neověřeno.** Není zapojena do
projektu STM32: k tomu je potřeba I2C2 v `.ioc` (PH4/PH5, 400 kHz), GPIO pro RESET/INT/ALERT a task, který bude ovladač volat.

Chybí: automatický práh a sweep, samokalibrace a EEPROM 24LC256, nastavení sondy, SCPI, volba hrany v FPGA.
