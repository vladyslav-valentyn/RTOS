#include <stdio.h>
#include <stdint.h>

/* FreeRTOS includes */
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

/*
 * ЛАБОРАТОРНА РОБОТА №4: Binary Semaphore, Counting Semaphore, Mutex у FreeRTOS
 * Студент: Мусалямов Владислав (ID = 13 -> Варіант 13)
 *
 * Режими демонстрації (DEMO_MODE):
 * 1 - Крок 1: Binary Semaphore ("Сигналізація" Sender -> Receiver)
 * 2 - Крок 2: Counting Semaphore ("Пул ресурсів" на 3 слоти)
 * 3 - Крок 4: Mutex ("Спільна консоль" без змішування тексту)
 * 4 - Крок 5: Варіант 13 — Пул з'єднань TCP (максимум 4 активних клієнти, робота 700 мс)
 */
#define DEMO_MODE               4

 /* Параметри для Варіанта 13 (TCP Connection Pool) */
#define MAX_TCP_CONNECTIONS     4
#define NUM_TCP_CLIENTS         7
#define TCP_WORK_TIME_MS        700

/* Дескриптори примітивів синхронізації */
static SemaphoreHandle_t xBinarySem = NULL;
static SemaphoreHandle_t xCountingSem = NULL;
static SemaphoreHandle_t xConsoleMutex = NULL;
static SemaphoreHandle_t xTcpPoolSem = NULL;

/* Допоміжна функція безпечного виводу в консоль через Mutex */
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

/* =========================================================================
 * РЕЖИМ 1: Binary Semaphore (Сигналізація між двома задачами)
 * ========================================================================= */
static void vBinarySenderTask(void* pvParameters)
{
    (void)pvParameters;
    char buf[96];

    for (;;)
    {
        vTaskDelay(pdMS_TO_TICKS(600));
        snprintf(buf, sizeof(buf), "[Sender]   Sending signal at tick %lu...\n",
            (unsigned long)xTaskGetTickCount());
        prvSafePrint(buf);

        xSemaphoreGive(xBinarySem);
    }
}

static void vBinaryReceiverTask(void* pvParameters)
{
    (void)pvParameters;
    char buf[96];

    for (;;)
    {
        if (xSemaphoreTake(xBinarySem, portMAX_DELAY) == pdPASS)
        {
            snprintf(buf, sizeof(buf), "[Receiver] Signal RECEIVED at tick %lu!\n\n",
                (unsigned long)xTaskGetTickCount());
            prvSafePrint(buf);
        }
    }
}

/* =========================================================================
 * РЕЖИМ 2: Counting Semaphore (Загальний пул на 3 ресурси для 5 задач)
 * ========================================================================= */
static void vResourceUserTask(void* pvParameters)
{
    int id = (int)(uintptr_t)pvParameters;
    char buf[112];

    for (;;)
    {
        snprintf(buf, sizeof(buf), "[Worker %d] Waiting for resource slot...\n", id);
        prvSafePrint(buf);

        if (xSemaphoreTake(xCountingSem, portMAX_DELAY) == pdPASS)
        {
            UBaseType_t freeSlots = uxSemaphoreGetCount(xCountingSem);
            snprintf(buf, sizeof(buf), "[Worker %d] ACQUIRED slot (free: %lu/3) at tick %lu\n",
                id, (unsigned long)freeSlots, (unsigned long)xTaskGetTickCount());
            prvSafePrint(buf);

            vTaskDelay(pdMS_TO_TICKS(800));

            xSemaphoreGive(xCountingSem);
            snprintf(buf, sizeof(buf), "[Worker %d] RELEASED slot at tick %lu\n",
                id, (unsigned long)xTaskGetTickCount());
            prvSafePrint(buf);
        }

        vTaskDelay(pdMS_TO_TICKS(300 + id * 100));
    }
}

/* =========================================================================
 * РЕЖИМ 3: Mutex (Взаємовиключення при багаторядковому виводі в консоль)
 * ========================================================================= */
static void vMutexPrinterTask(void* pvParameters)
{
    int id = (int)(uintptr_t)pvParameters;

    for (;;)
    {
        if (xSemaphoreTake(xConsoleMutex, portMAX_DELAY) == pdPASS)
        {
            printf("--- [Task %d] START critical print block (tick %lu) ---\n",
                id, (unsigned long)xTaskGetTickCount());
            vTaskDelay(pdMS_TO_TICKS(50)); /* Імітація повільного інтерфейсу виводу */
            printf("    [Task %d] Line 1: Sensor calibration OK\n", id);
            vTaskDelay(pdMS_TO_TICKS(50));
            printf("--- [Task %d] END critical print block ---\n\n", id);
            fflush(stdout);

            xSemaphoreGive(xConsoleMutex);
        }

        vTaskDelay(pdMS_TO_TICKS(250 + id * 80));
    }
}

/* =========================================================================
 * РЕЖИМ 4: ВАРІАНТ 13 — Пул з'єднань TCP (макс. 4 активних клієнти, 700 мс)
 * ========================================================================= */
static void vTcpClientTask(void* pvParameters)
{
    int clientId = (int)(uintptr_t)pvParameters;
    char buf[128];

    for (;;)
    {
        snprintf(buf, sizeof(buf), "[TCP Client %d] Requesting connection (waiting in queue)...\n",
            clientId);
        prvSafePrint(buf);

        /* Очікування вільного слота у пулі з'єднань TCP */
        if (xSemaphoreTake(xTcpPoolSem, portMAX_DELAY) == pdPASS)
        {
            UBaseType_t freeConns = uxSemaphoreGetCount(xTcpPoolSem);
            UBaseType_t activeConns = MAX_TCP_CONNECTIONS - freeConns;

            snprintf(buf, sizeof(buf),
                "[TCP Client %d] CONNECTED! Active sessions: %lu/%d (tick %lu)\n",
                clientId,
                (unsigned long)activeConns,
                MAX_TCP_CONNECTIONS,
                (unsigned long)xTaskGetTickCount());
            prvSafePrint(buf);

            /* Робота активного TCP-з'єднання тривалістю 700 мс */
            vTaskDelay(pdMS_TO_TICKS(TCP_WORK_TIME_MS));

            /* Звільнення з'єднання */
            xSemaphoreGive(xTcpPoolSem);

            snprintf(buf, sizeof(buf),
                "[TCP Client %d] DISCONNECTED. Slot released at tick %lu\n",
                clientId,
                (unsigned long)xTaskGetTickCount());
            prvSafePrint(buf);
        }

        /* Пауза перед наступною спробою підключення клієнта */
        vTaskDelay(pdMS_TO_TICKS(300 + clientId * 90));
    }
}

/* =========================================================================
 * ТОЧКА ВХОДУ
 * ========================================================================= */
void main_blinky(void)
{
    xConsoleMutex = xSemaphoreCreateMutex();
    configASSERT(xConsoleMutex != NULL);

#if (DEMO_MODE == 1)
    printf("=== FreeRTOS Lab 4 (Step 1): Binary Semaphore Demo ===\n\n");
    xBinarySem = xSemaphoreCreateBinary();
    configASSERT(xBinarySem != NULL);

    xTaskCreate(vBinarySenderTask, "Sender", 1024, NULL, 2, NULL);
    xTaskCreate(vBinaryReceiverTask, "Receiver", 1024, NULL, 1, NULL);

#elif (DEMO_MODE == 2)
    printf("=== FreeRTOS Lab 4 (Step 2): Counting Semaphore Demo (Max 3) ===\n\n");
    xCountingSem = xSemaphoreCreateCounting(3, 3);
    configASSERT(xCountingSem != NULL);

    for (int i = 1; i <= 5; i++)
    {
        xTaskCreate(vResourceUserTask, "Worker", 1024, (void*)(uintptr_t)i, 1, NULL);
    }

#elif (DEMO_MODE == 3)
    printf("=== FreeRTOS Lab 4 (Step 4): Mutex Shared Console Demo ===\n\n");
    for (int i = 1; i <= 3; i++)
    {
        xTaskCreate(vMutexPrinterTask, "Printer", 1024, (void*)(uintptr_t)i, 1, NULL);
    }

#else /* DEMO_MODE == 4: Індивідуальне завдання — Варіант 13 */
    printf("=== FreeRTOS Lab 4: Musaliamov Vladyslav (Variant 13 - TCP Pool) ===\n");
    printf("Max active TCP connections: %d | Total clients: %d | Session time: %d ms\n\n",
        MAX_TCP_CONNECTIONS, NUM_TCP_CLIENTS, TCP_WORK_TIME_MS);
    fflush(stdout);

    /* Створення лічильного семафора на 4 одночасні TCP-з'єднання */
    xTcpPoolSem = xSemaphoreCreateCounting(MAX_TCP_CONNECTIONS, MAX_TCP_CONNECTIONS);
    configASSERT(xTcpPoolSem != NULL);

    /* Створення 7 задач-клієнтів */
    for (int i = 1; i <= NUM_TCP_CLIENTS; i++)
    {
        xTaskCreate(vTcpClientTask, "TCP_Client", 1024, (void*)(uintptr_t)i, 1, NULL);
    }
#endif

    vTaskStartScheduler();

    for (;;);
}

void vBlinkyKeyboardInterruptHandler(int xKeyPress)
{
    (void)xKeyPress;
}