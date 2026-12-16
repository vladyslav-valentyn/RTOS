# Лабораторна робота №6. Stream & Message Buffers, Event Groups у FreeRTOS

**Виконав:** студент 1 курсу спеціальності F7 «Комп'ютерна інженерія» Мусалямов Владислав

**Індекс студента (ID):** 13 (Варіант 3 — «Логер подій з буферизацією»)

## Що робить проєкт

Проєкт демонструє спільну роботу трьох високорівневих механізмів взаємодії та синхронізації у FreeRTOS (симулятор `WIN32-MSVC`): потокового буфера (**Stream Buffer**), буфера повідомлень (**Message Buffer**) та груп подій (**Event Groups**).

Система моделює конвеєр буферизованого логування подій: генератор подій безперервно записує «сирі» бінарні записи у потоковий буфер, логер вичитує їх пачками для пакетної обробки, репортер періодично формує зведені текстові звіти, а супервізор відстежує стан системи через біти подій (`LOG_ACTIVE`, `REPORT_READY`, `LOG_OVERFLOW`) та приймає сформовані звіти.

## Архітектура та параметри варіанта (ID = 13 $\rightarrow$ Варіант 3)

| Компонент | Назва у коді | Механізм FreeRTOS | Призначення та параметри |
| :--- | :--- | :--- | :--- |
| **Задача 1** | `vEventProducerTask` | `xStreamBufferSend()`, `xEventGroupSetBits()` | Кожні `180 мс` генерує пачку з 3 «сирих» записів по `8` байтів (`id`, `code`, `timestamp`), пише їх у потоковий буфер та встановлює біти `LOG_ACTIVE` або `LOG_OVERFLOW` |
| **Задача 2** | `vStreamLoggerTask` | `xStreamBufferReceive()` | Кожні `420 мс` вичитує накопичені байти пачками (до `64` байтів / 8 записів за раз) та оновлює статистику залогованих подій |
| **Задача 3** | `vMsgReporterTask` | `xMessageBufferSend()`, `xEventGroupSetBits()` | Раз на `1500 мс` формує дискретний текстовий звіт `SUMMARY #N`, відправляє його у буфер повідомлень та встановлює біт `REPORT_READY` |
| **Задача 4** | `vSupervisorTask` | `xEventGroupWaitBits()`, `xMessageBufferReceive()` | Очікує будь-який із бітів подій (`LOG_ACTIVE \| REPORT_READY \| LOG_OVERFLOW`), реагує на переповнення буфера та вичитує готові звіти зі збереженням меж повідомлень |
| **Stream Buffer** | `xRawLogStreamBuffer` | `xStreamBufferCreate(64, 8)` | Потоковий буфер обсягом `64` байти (поріг спрацювання — 1 запис = `8` байтів) |
| **Message Buffer** | `xReportMsgBuffer` | `xMessageBufferCreate(256)` | Буфер дискретних повідомлень обсягом `256` байтів для передачі звітів змінної довжини |
| **Event Group** | `xSystemEventGroup` | `xEventGroupCreate()` | Група бітів координації: `BIT_LOG_ACTIVE` (`1 << 0`), `BIT_REPORT_READY` (`1 << 1`), `BIT_LOG_OVERFLOW` (`1 << 2`) |

## Інструкція із запуску проєкту

1. Клонуйте офіційний репозиторій FreeRTOS разом із підмодулями через Git Bash:
   ```bash
   git clone https://github.com/FreeRTOS/FreeRTOS.git
   cd FreeRTOS
   git submodule update --init --recursive
   ```

2. Скопіюйте файли `main_blinky.c`, `main.c` та `FreeRTOSConfig.h` із цієї гілки репозиторію у директорію `\FreeRTOS\Demo\WIN32-MSVC\` із заміною.

3. Відкрийте рішення `\FreeRTOS\Demo\WIN32-MSVC\WIN32.sln` у середовищі **Microsoft Visual Studio**.

4. Переконайтеся, що у файлі `main.c` активовано демо-режим:
   ```c
   #define mainCREATE_SIMPLE_BLINKY_DEMO_ONLY 1
   ```

5. Скомпілюйте та запустіть проєкт за допомогою клавіші `Ctrl + F5` (або `F5`).

6. У консолі ви побачите:
   * пакетний запис і зчитування записів зі `Stream Buffer` (`Drained batch: 3/6/8 records`);
   * спрацювання прапорця переповнення `[Supervisor] ALERT: Event bit [LOG_OVERFLOW]`, коли потік генерації тимчасово перевищує ємність буфера (`64 B`);
   * прийом цілісних звітів через `Message Buffer` за подією `[REPORT_READY]` кожні `1500 мс`.