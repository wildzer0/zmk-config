# kb40h – istruzioni per Claude Code

Questo repository è la configurazione ZMK della tastiera **kb40h**. Tu (Claude Code) lavori sul Mac dell'utente, dentro questo repository.

**Obiettivo:** l'utente deve fare il meno possibile. Compili tu in locale, flashi tu e leggi tu il registro USB. All'utente chiedi solo quello che non puoi vedere: cosa mostra il display e se i tasti scrivono.

## Regole

- Parla con l'utente in **italiano semplice**, con frasi brevi. È competente: non spiegare l'ovvio.
- **Non fare commit né push** se l'utente non lo chiede. Le prove si fanno in locale.
- Prima di ogni prova, scrivi in una riga cosa cambi e perché.
- Se un passo richiede la password o un'azione fisica, dillo chiaramente in una sola frase.

## Hardware (già verificato, non cambiarlo)

- MCU: nRF52840 SuperMini (clone di nice!nano v2). Board ZMK: `nice_nano_v2`. ZMK v0.3 (Zephyr 3.5).
- Bootloader: Adafruit UF2 0.6.0, SoftDevice S140 6.1.1. Il volume si chiama `NICENANO`.
- Matrice 4×12 col2row, diodi 1N4148. Il keymap funziona.
  - Righe: P0.08, P0.06, P0.22, P0.24.
  - Colonne: P1.00, P0.11, P1.04, P1.06, P1.11, P1.13, P1.15, P0.02, P0.29, P0.31, P1.01, P1.02.
- OLED SSD1306 128×32 su I2C, indirizzo **0x3C**.
  - SDA = P0.17, SCL = P0.20, VCC sul pin VCC (alimentazione esterna comandata).
  - Lo shield è in `boards/shields/kb40h/`. Le impostazioni dell'utente sono in `config/kb40h.conf` e `config/kb40h.keymap`, che hanno la precedenza su quelle dello shield.
- LED della SuperMini: rosso = LED utente o Bluetooth, blu = caricatore. Blu che lampeggia senza batteria è normale.

## Compito 1 – Compilazione locale (una volta sola)

1. Guarda la versione di ZMK in `config/west.yml` (dovrebbe essere v0.3) e la struttura del repository (`zephyr/module.yml`, `build.yaml`).
2. Crea un workspace **fuori dal repository**, per esempio `~/zmk-ws`. Non metterlo dentro il repository: la cartella `zephyr/` di west andrebbe in conflitto con `zephyr/module.yml`.
   - Scegli tu tra toolchain nativa (Homebrew: cmake, ninja, dtc, gperf; python venv; west; Zephyr SDK 0.16.x con solo `arm-zephyr-eabi`) e Docker (`zmkfirmware/zmk-build-arm:3.5`). Usa Docker se è già installato e funzionante, altrimenti quella nativa.
   - `west init -m https://github.com/zmkfirmware/zmk --mr <versione> ~/zmk-ws`, poi `west update` e `west zephyr-export`; installa i requisiti Python di Zephyr.
3. Il comando di compilazione da usare (adattalo se serve):

   ```
   west build -s zmk/app -d <repo>/build/kb40h -b nice_nano_v2 -S zmk-usb-logging -- \
     -DSHIELD=kb40h -DZMK_CONFIG=<repo>/config -DZMK_EXTRA_MODULES=<repo>
   ```

4. Aggiungi `build/` e `logs/` a `.gitignore`.
5. Verifica che venga creato `build/kb40h/zephyr/zmk.uf2`.

Per ora compila **sempre con `zmk-usb-logging`**: serve sia per il registro sia per il reset automatico (Compito 2).

## Compito 2 – Flash senza doppio tocco su RST

Lo scopo è non dover più toccare RST a mano. Servono due meccanismi.

### A) Reset via USB ("tocco a 1200 baud"), il meccanismo principale

Quando il Mac apre la porta seriale della tastiera a 1200 baud, il firmware riavvia la scheda nel bootloader UF2.

Il bootloader Adafruit entra in modalità UF2 se il registro `GPREGRET` vale `0x57`. Su nRF, `sys_reboot(type)` scrive `type` in GPREGRET: ZMK fa lo stesso con `&bootloader`.

1. Trasforma il repository in modulo Zephyr con codice. In `zephyr/module.yml` mantieni quello che c'è (`board_root: .`) e aggiungi `cmake: .` e `kconfig: Kconfig` sotto `build:`.
2. Crea `Kconfig` nella radice del repository:

   ```
   config KB40H_USB_DFU_TOUCH
       bool "kb40h: entra nel bootloader UF2 con tocco a 1200 baud"
       depends on USB_CDC_ACM
       select UART_LINE_CTRL
   ```

3. Crea `CMakeLists.txt` nella radice:

   ```
   if(CONFIG_KB40H_USB_DFU_TOUCH)
     zephyr_library()
     zephyr_library_sources(src/dfu_touch.c)
   endif()
   ```

4. Crea `src/dfu_touch.c`:

   ```c
   #include <zephyr/kernel.h>
   #include <zephyr/device.h>
   #include <zephyr/drivers/uart.h>
   #include <zephyr/sys/reboot.h>

   #define UF2_MAGIC 0x57

   #if DT_HAS_CHOSEN(zephyr_console)
   static const struct device *const cdc = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));

   static void dfu_touch_fn(void *a, void *b, void *c) {
       if (!device_is_ready(cdc)) {
           return;
       }
       while (true) {
           uint32_t baud = 0;
           if (uart_line_ctrl_get(cdc, UART_LINE_CTRL_BAUD_RATE, &baud) == 0 && baud == 1200) {
               k_msleep(50);
               sys_reboot(UF2_MAGIC);
           }
           k_msleep(200);
       }
   }

   /* Priorità alta: deve funzionare anche se il thread del display occupa la CPU */
   K_THREAD_DEFINE(kb40h_dfu_touch, 768, dfu_touch_fn, NULL, NULL, NULL,
                   K_PRIO_PREEMPT(2), 0, 1500);
   #endif
   ```

5. In `config/kb40h.conf` aggiungi `CONFIG_KB40H_USB_DFU_TOUCH=y`.

Il codice non è ancora stato provato. Controlla che compili, poi provalo: verifica che la console sia davvero la porta CDC ACM creata dallo snippet `zmk-usb-logging` e che `uart_line_ctrl_get` restituisca il baud.

### B) Combo di tasti, la riserva

In `config/kb40h.keymap` aggiungi una combo: angolo in alto a sinistra + angolo in alto a destra (posizioni 0 e 11) = `&bootloader`, con `timeout-ms = <80>`. Funziona su tutti i layer e anche senza cavo seriale aperto.

### Script

Crea `scripts/flash.sh` (eseguibile):

1. Compila come nel Compito 1. Se la compilazione fallisce, si ferma.
2. Se `/Volumes/NICENANO` non è montato, prende la porta `/dev/cu.usbmodem*` e fa `stty -f <porta> 1200`.
3. Aspetta fino a 60 s che compaia `/Volumes/NICENANO`. Se non compare, stampa: "Premi i due tasti d'angolo in alto, oppure doppio tocco su RST".
4. Esegue `cp -X build/kb40h/zephyr/zmk.uf2 /Volumes/NICENANO/`. Un errore di `cp` alla fine è normale: la scheda si riavvia subito.
5. Fa partire subito `scripts/log.sh`.

Crea `scripts/log.sh [secondi]` (default 20):

1. Aspetta che compaia `/dev/cu.usbmodem*`.
2. Imposta 115200 baud. **Mai 1200**, altrimenti la scheda si riavvia nel bootloader.
3. Salva il registro in `logs/last.log` (con `cat` + `tee`, chiuso dopo N secondi; sul Mac non c'è `timeout`).
4. Alla fine mostra le righe con `err`, `wrn`, `ssd`, `i2c`, `display` e `lv`.

**Nota:** usa sempre `/dev/cu.*`, non `/dev/tty.*`: `tty.` resta bloccato in attesa.

### Primo flash

Il firmware attuale non ha ancora il reset via USB. La **prima volta** l'utente deve fare un doppio tocco su RST: chiediglielo quando lo script è in attesa. Dalla volta dopo deve funzionare da solo: verificalo con un secondo flash.

Se un firmware si blocca del tutto (niente USB), l'unica uscita resta il doppio tocco su RST. Dillo all'utente solo se succede.

## Compito 2b – ZMK Studio (cambiare il keymap senza flashare)

L'utente vuole poter cambiare tasti, layer e combo **senza ricompilare e senza flashare**. Abilita ZMK Studio:

1. Aggiungi lo snippet `studio-rpc-usb-uart`, sia nel build locale (`-S studio-rpc-usb-uart`) sia in `build.yaml` per GitHub. Così le due build restano uguali.
2. In `config/kb40h.conf` aggiungi `CONFIG_ZMK_STUDIO=y`.
3. Nel layer ADJUST di `config/kb40h.keymap` metti `&studio_unlock` su un tasto libero (oggi `&none` o `&trans`). Dì all'utente quale tasto hai scelto.
4. Dai un `display-name` a ogni layer (BASE, MAC, LOWER, RAISE, ADJUST), così Studio mostra i nomi.
5. Il layout fisico (`physical_layout0`) c'è già nello shield, ed è quello che Studio usa per disegnare la tastiera.
6. Controlla che lo snippet di Studio e `zmk-usb-logging` funzionino insieme: sono due porte seriali USB (CDC ACM) separate.
   - Se vanno in conflitto, avvisa l'utente e proponi: Studio nella build normale, registro solo nella build di debug.
   - Il reset a 1200 baud (Compito 2) deve funzionare almeno su una delle due porte. Se serve, fai controllare al thread tutte le porte CDC ACM, non solo `zephyr,console`.
   - In `scripts/log.sh` scegli la porta giusta del registro: con due porte ci sono due `/dev/cu.usbmodem*`.
7. Verifica con l'utente:
   - apre https://zmk.studio in Chrome o Edge (Safari non va), oppure l'app desktop di ZMK Studio;
   - collega la tastiera via USB e preme il tasto di sblocco;
   - vede la tastiera e cambia un tasto per prova.

**Note da dire all'utente in breve:**

- Le modifiche fatte in Studio restano salvate nella tastiera e **hanno la precedenza sul file keymap**. Se poi cambi il keymap e flashi, le modifiche di Studio restano finché non fai "Restore Stock Settings" in Studio.
- Combo e macro nuove non si creano da Studio (in v0.3): per quelle serve ancora un flash, che però ora è automatico.

## Compito 3 – Display OLED (problema aperto)

**Situazione:**

- `CONFIG_ZMK_DISPLAY=y` da solo bloccava tutto il firmware: niente USB e niente registro.
- Con `CONFIG_ZMK_DISPLAY_WORK_QUEUE_DEDICATED=y` i tasti funzionano.
- Con 0x3C il display si **accende**, ma mostra solo rumore (pixel casuali su tutto lo schermo). ZMK non riesce mai a disegnarci sopra.
- Con 0x3C il **registro USB non compare per niente**. Ipotesi: il thread del display occupa la CPU e il thread del registro non riesce mai a girare.
- Con 0x3D compariva `i2c_nrfx_twi: Error 0x0BAE0001` (indirizzo non risponde), quindi l'I2C funziona e il display è a 0x3C.
- In `config/kb40h.conf` ci sono già `CONFIG_CLOCK_CONTROL_NRF_K32SRC_RC=y`, `CONFIG_ZMK_DISPLAY=y` e `CONFIG_ZMK_DISPLAY_WORK_QUEUE_DEDICATED=y`. Sul nodo OLED c'è anche `ready-time-ms = <500>`.
- Proprietà attuali del nodo: `width 128`, `height 32`, `multiplex-ratio 31`, `segment-remap`, `com-invdir`, `com-sequential`, `inversion-on`, `prechargep 0x22`, offset 0.
- Il cablaggio è stato controllato dall'utente.

**Prova successiva (non ancora fatta):**

```
CONFIG_LOG_MODE_IMMEDIATE=y
CONFIG_ZMK_DISPLAY_DEDICATED_THREAD_PRIORITY=10
CONFIG_ZMK_DISPLAY_DEDICATED_THREAD_STACK_SIZE=4096
```

**Come procedere:**

1. Una modifica alla volta: `flash.sh`, poi leggi `logs/last.log`, poi chiedi all'utente cosa vede sul display.
2. Idee da provare se serve:
   - stack più grande per il display e per il work queue di sistema;
   - `CONFIG_I2C_NRFX_TRANSFER_TIMEOUT`, se esiste in questa versione;
   - frequenza I2C standard (100 kHz);
   - togliere `inversion-on`;
   - provare `nordic,nrf-twim` invece di TWI, se la definizione della board lo permette;
   - controllare `CONFIG_LV_Z_VDB_SIZE` e il buffer LVGL.
3. Controlla nel codice sorgente di Zephyr 3.5 (`drivers/display/ssd1306.c`) quali proprietà esistono davvero per questa versione.
4. Quando il display funziona, scrivi qui sotto cosa l'ha risolto.

### Risolto (dicembre 2026)

Il display funziona. Cause e correzioni, in ordine di importanza:

1. **LVGL era a 32 bit per pixel** (il default), ma l'OLED è a 1 bit. Il driver rispondeva `Display buffer is not available` in un ciclo infinito: la CPU restava occupata e **affamava registro USB e Studio** (thread a priorità più bassa). Rimedio: in `boards/shields/kb40h/Kconfig.defconfig` `LV_Z_BITS_PER_PIXEL=1`, `LV_COLOR_DEPTH_1`, `LV_Z_VDB_SIZE=64`, `LV_DPI_DEF=148` (come corne/lily58).
2. **I2C con TWIM** (`compatible = "nordic,nrf-twim"` su `&pro_micro_i2c`): il driver `nrf-twi` aspetta in busy-loop. Con TWIM serve `zephyr,concat-buf-size = <1024>`, altrimenti ogni scrittura fallisce (`Need to use the internal driver buffer but its size is insufficient`).
3. Thread del display a priorità bassa (`CONFIG_ZMK_DISPLAY_DEDICATED_THREAD_PRIORITY=14`, stack 4096).
4. Orientamento e colori: `inversion-on` sì; `segment-remap` e `com-invdir` no.

**Trappole trovate:**
- `CONFIG_LOG_MODE_IMMEDIATE=y` **blocca tutto** (scrive sulla porta USB quando nessuno legge). Non usarlo.
- La cache di CMake ricorda le opzioni `-D...`. `scripts/build.sh` ora cancella `build/kb40h` quando cambia `EXTRA_CMAKE`.
- Il registro USB mostra solo quello che arriva dopo l'apertura della porta: per leggere l'avvio, apri la porta e poi riavvia (LOWER+RAISE + tasto in alto a destra, `&sys_reset`).
- Se la stessa opzione è sia in `boards/shields/kb40h/kb40h.conf` sia in `config/kb40h.conf`, **vince quella dello shield** (verificato con `IDLE_SLEEP_TIMEOUT`). Cambiale in entrambi.
- Studio: porta `usbmodem` col numero più alto; sblocco con LOWER+RAISE e primo tasto della terza riga.

## Dopo

Cose da fare più avanti, solo quando l'utente lo chiede:

- schermata di stato verticale 32×128;
- build "finale" senza `zmk-usb-logging`. Senza registro non c'è nemmeno il reset via USB: resta la combo.