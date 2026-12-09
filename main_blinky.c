#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

/* FreeRTOS includes */
#include "FreeRTOS.h"
#include "task.h"
#include "timers.h"
#include "semphr.h"

/*
 * ЛАБОРАТОРНА РОБОТА №5: Direct-to-Task Notifications та Software Timers у FreeRTOS
 * Студент: Мусалямов Владислав (ID = 13 -> Варіант 1)
 * Сюжет: "Консольна кнопка та миготіння LED"
 */

#define HEARTBEAT_PERIOD_MS     500
#define DEBOUNCE_DELAY_MS       300
#define STATS_REPORT_PERIOD_MS  2000

 /* Дескриптори задач */
static TaskHandle_t xInputTaskHandle = NULL;
static TaskHandle_t xLedTaskHandle = NULL;
static TaskHandle_t xLoggerTaskHandle = NULL;

/* Дескриптори програмних таймерів */
static TimerHandle_t xHeartbeatTimer = NULL;
static TimerHandle_t xDebounceTimer = NULL;

/* М'ютекс для безпечного виводу в консоль */
static SemaphoreHandle_t xConsoleMutex = NULL;

/* Допоміжна функція синхронізованого друку в консоль */
static void prvSafePrint(const char* pcMessage)
{
    if (xConsoleMutex != NULL)
    {
        if (xSemaphoreTake(xConsoleMutex, portMAX_DELAY) == pdPASS)
        {
            printf("%s", pcMessage);
            fflush(stdout);
            xSemaphoreGive(xConsoleMutex);
        }
    }
    else
    {
        printf("%s", pcMessage);
        fflush(stdout);
    }
}

/* Опитування фізичного натискання клавіш через Win32 API (не залежить від розкладки та stdin) */
static int prvPollKeyWin32(void)
{
    static bool bKeyWasDown = false;
    int detectedKey = 0;

    if (GetAsyncKeyState(VK_SPACE) & 0x8000)
    {
        detectedKey = ' ';
    }
    else
    {
        for (int vk = '0'; vk <= 'Z'; vk++)
        {
            if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z'))
            {
                if (GetAsyncKeyState(vk) & 0x8000)
                {
                    detectedKey = vk;
                    break;
                }
            }
        }
    }

    if (detectedKey != 0)
    {
        if (!bKeyWasDown)
        {
            bKeyWasDown = true;
            return detectedKey;
        }
        return 0;
    }

    bKeyWasDown = false;
    return 0;
}

/* =========================================================================
 * CALLBACKS ПРОГРАМНИХ ТАЙМЕРІВ
 * ========================================================================= */

 /* Періодичний таймер (500 мс): heartbeat системи */
static void vHeartbeatTimerCallback(TimerHandle_t xTimer)
{
    (void)xTimer;
    char buf[96];

    snprintf(buf, sizeof(buf), "[Timer: Heartbeat] System alive pulse (tick %lu)\n",
        (unsigned long)xTaskGetTickCount());
    prvSafePrint(buf);
}

/* Одноразовий таймер (300 мс): завершення блокування антизалипання кнопки */
static void vDebounceTimerCallback(TimerHandle_t xTimer)
{
    (void)xTimer;
    char buf[96];

    snprintf(buf, sizeof(buf), "[Timer: Debounce]  300 ms elapsed -> button unlocked (tick %lu)\n",
        (unsigned long)xTaskGetTickCount());
    prvSafePrint(buf);
}

/* =========================================================================
 * ЗАДАЧІ ДЕМО-ПРОЄКТУ
 * ========================================================================= */

 /* Задача 1: зчитування клавіш, антизалипання (one-shot таймер) та підрахунок натискань */
static void vInputTask(void* pvParameters)
{
    (void)pvParameters;
    char buf[112];
    uint32_t ulTotalPresses = 0;
    TickType_t xLastStatsTick = xTaskGetTickCount();

    for (;;)
    {
        int ch = prvPollKeyWin32();

        if (ch != 0)
        {
            if (xTimerIsTimerActive(xDebounceTimer) != pdFALSE)
            {
                snprintf(buf, sizeof(buf),
                    "[InputTask]  Key '%c' ignored (debounce active 300 ms)\n",
                    (char)ch);
                prvSafePrint(buf);
            }
            else
            {
                /* Запускаємо одноразовий таймер антизалипання на 300 мс */
                xTimerStart(xDebounceTimer, 0);

                snprintf(buf, sizeof(buf),
                    "[InputTask]  Button pressed ('%c') at tick %lu -> notifying LedTask\n",
                    (char)ch,
                    (unsigned long)xTaskGetTickCount());
                prvSafePrint(buf);

                /* 1. Сигналізуємо LedTask про необхідність перемкнути LED */
                xTaskNotifyGive(xLedTaskHandle);

                /* 2. Інкрементуємо власний лічильник натискань (counting notification) */
                xTaskNotifyGive(xInputTaskHandle);
            }
        }

        /* Періодичний збір накопичених натискань через ulTaskNotifyTake як лічильний семафор */
        if ((xTaskGetTickCount() - xLastStatsTick) >= pdMS_TO_TICKS(STATS_REPORT_PERIOD_MS))
        {
            xLastStatsTick = xTaskGetTickCount();

            uint32_t ulNewPresses = ulTaskNotifyTake(pdTRUE, 0);
            if (ulNewPresses > 0)
            {
                ulTotalPresses += ulNewPresses;
                snprintf(buf, sizeof(buf),
                    "[InputTask]  >>> Total presses = %lu (new in batch: %lu) <<<\n",
                    (unsigned long)ulTotalPresses,
                    (unsigned long)ulNewPresses);
                prvSafePrint(buf);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

/* Задача 2: очікує notification від InputTask, змінює стан LED і сповіщає LoggerTask */
static void vLedTask(void* pvParameters)
{
    (void)pvParameters;
    bool bLedState = false;
    char buf[96];

    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        bLedState = !bLedState;

        snprintf(buf, sizeof(buf), "[LedTask]    LED %s (tick %lu)\n",
            bLedState ? "ON" : "OFF",
            (unsigned long)xTaskGetTickCount());
        prvSafePrint(buf);

        xTaskNotify(xLoggerTaskHandle, (uint32_t)bLedState, eSetValueWithOverwrite);
    }
}

/* Задача 3: приймає стан LED як значення notification і веде журнал подій */
static void vLoggerTask(void* pvParameters)
{
    (void)pvParameters;
    uint32_t ulReceivedState = 0;
    char buf[112];

    for (;;)
    {
        if (xTaskNotifyWait(0x00, 0xFFFFFFFFUL, &ulReceivedState, portMAX_DELAY) == pdPASS)
        {
            snprintf(buf, sizeof(buf),
                "[LoggerTask] Log entry: LED switched to %s at tick %lu\n",
                (ulReceivedState != 0) ? "LED ON" : "LED OFF",
                (unsigned long)xTaskGetTickCount());
            prvSafePrint(buf);
        }
    }
}

/* =========================================================================
 * ТОЧКА ВХОДУ
 * ========================================================================= */
void main_blinky(void)
{
    printf("=== FreeRTOS Lab 5: Musaliamov Vladyslav (Variant 1 - Button & LED) ===\n");
    printf("Press SPACE or any key (A-Z, 0-9) to toggle LED (300 ms debounce active).\n\n");
    fflush(stdout);

    xConsoleMutex = xSemaphoreCreateMutex();
    configASSERT(xConsoleMutex != NULL);

    xTaskCreate(vInputTask, "InputTask", 1024, NULL, 2, &xInputTaskHandle);
    xTaskCreate(vLedTask, "LedTask", 1024, NULL, 2, &xLedTaskHandle);
    xTaskCreate(vLoggerTask, "LoggerTask", 1024, NULL, 1, &xLoggerTaskHandle);

    xHeartbeatTimer = xTimerCreate("Heartbeat",
        pdMS_TO_TICKS(HEARTBEAT_PERIOD_MS),
        pdTRUE,
        NULL,
        vHeartbeatTimerCallback);
    configASSERT(xHeartbeatTimer != NULL);

    xDebounceTimer = xTimerCreate("Debounce",
        pdMS_TO_TICKS(DEBOUNCE_DELAY_MS),
        pdFALSE,
        NULL,
        vDebounceTimerCallback);
    configASSERT(xDebounceTimer != NULL);

    xTimerStart(xHeartbeatTimer, 0);

    vTaskStartScheduler();

    for (;;);
}

void vBlinkyKeyboardInterruptHandler(int xKeyPress)
{
    (void)xKeyPress;
}