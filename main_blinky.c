#include <stdio.h>
#include <stdint.h>

/* FreeRTOS includes */
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

/*
 * ЛАБОРАТОРНА РОБОТА №3: Черги (Queues) у FreeRTOS
 * Студент: Мусалямов Владислав (ID = 13 -> Варіант 3)
 * Структура: struct { uint32_t id; float temp; }
 * Тайм-аути: Send = 200 ms, Receive = 1000 ms
 */

 /* --- НАЛАШТУВАННЯ ДЛЯ БАЗОВОГО ЗАПУСКУ ТА ЕКСПЕРИМЕНТІВ (КРОК 6) --- */
#define QUEUE_LEN               10      /* Базово: 10; для експерименту: 1 */
#define PRODUCER_PRIORITY       1       /* Базово: 2 (Producer > Consumer); для експерименту: 1 */
#define CONSUMER_PRIORITY       2       /* Базово: 1; для експерименту: 2 (Consumer > Producer) */

#define SEND_TIMEOUT_MS         200
#define RECEIVE_TIMEOUT_MS      1000

#define PRODUCER_PERIOD_MS      200
#define CONSUMER_WORK_MS        350

/* Структура даних сенсора згідно з варіантом 3 */
typedef struct {
    uint32_t id;
    float    temp;
} SensorData_t;

#define QUEUE_ITEM_SIZE         sizeof(SensorData_t)

/* Дескриптор черги */
static QueueHandle_t qData = NULL;

/* Задача Producer: формує показники сенсора та відправляє у чергу */
static void vProducer(void* pvParameters)
{
    (void)pvParameters;
    SensorData_t txData = { .id = 0, .temp = 21.5f };

    for (;;)
    {
        txData.id++;
        txData.temp += 0.35f;
        if (txData.temp > 30.0f)
        {
            txData.temp = 21.5f;
        }

        if (xQueueSend(qData, &txData, pdMS_TO_TICKS(SEND_TIMEOUT_MS)) == pdPASS)
        {
            taskENTER_CRITICAL();
            printf("[Producer] Sent -> ID: %3lu | Temp: %.2f C (tick %lu, waiting: %lu)\n",
                (unsigned long)txData.id,
                txData.temp,
                (unsigned long)xTaskGetTickCount(),
                (unsigned long)uxQueueMessagesWaiting(qData));
            fflush(stdout);
            taskEXIT_CRITICAL();
        }
        else
        {
            taskENTER_CRITICAL();
            printf("[Producer] Queue full! Timeout %d ms (failed ID: %lu, tick %lu)\n",
                SEND_TIMEOUT_MS,
                (unsigned long)txData.id,
                (unsigned long)xTaskGetTickCount());
            fflush(stdout);
            taskEXIT_CRITICAL();
        }

        vTaskDelay(pdMS_TO_TICKS(PRODUCER_PERIOD_MS));
    }
}

/* Задача Consumer: читає структуру з черги та обробляє її */
static void vConsumer(void* pvParameters)
{
    (void)pvParameters;
    SensorData_t rxData;

    for (;;)
    {
        if (xQueueReceive(qData, &rxData, pdMS_TO_TICKS(RECEIVE_TIMEOUT_MS)) == pdPASS)
        {
            taskENTER_CRITICAL();
            printf("[Consumer] Got  <- ID: %3lu | Temp: %.2f C (tick %lu)\n",
                (unsigned long)rxData.id,
                rxData.temp,
                (unsigned long)xTaskGetTickCount());
            fflush(stdout);
            taskEXIT_CRITICAL();
        }
        else
        {
            taskENTER_CRITICAL();
            printf("[Consumer] Timeout %d ms waiting for data (tick %lu)\n",
                RECEIVE_TIMEOUT_MS,
                (unsigned long)xTaskGetTickCount());
            fflush(stdout);
            taskEXIT_CRITICAL();
        }

        /* Імітація часу обробки отриманого пакета */
        vTaskDelay(pdMS_TO_TICKS(CONSUMER_WORK_MS));
    }
}

void main_blinky(void)
{
    printf("=== FreeRTOS Lab 3: Musaliamov Vladyslav (Variant 3 - Queues) ===\n");
    printf("Queue len: %d | Producer prio: %d | Consumer prio: %d\n\n",
        QUEUE_LEN, PRODUCER_PRIORITY, CONSUMER_PRIORITY);
    fflush(stdout);

    /* Створення черги для структур SensorData_t */
    qData = xQueueCreate(QUEUE_LEN, QUEUE_ITEM_SIZE);
    configASSERT(qData != NULL);

    /* Створення задач Producer та Consumer */
    xTaskCreate(vProducer, "Producer", 1024, NULL, PRODUCER_PRIORITY, NULL);
    xTaskCreate(vConsumer, "Consumer", 1024, NULL, CONSUMER_PRIORITY, NULL);

    /* Запуск планувальника */
    vTaskStartScheduler();

    for (;;);
}

void vBlinkyKeyboardInterruptHandler(int xKeyPress)
{
    (void)xKeyPress;
}