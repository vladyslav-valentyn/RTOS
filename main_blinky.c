#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

/* FreeRTOS includes */
#include "FreeRTOS.h"
#include "task.h"
#include "stream_buffer.h"
#include "message_buffer.h"
#include "event_groups.h"
#include "semphr.h"

/*
 * ЛАБОРАТОРНА РОБОТА №6: Stream & Message Buffers, Event Groups у FreeRTOS
 * Студент: Мусалямов Владислав (ID = 13 -> Варіант 3)
 * Сюжет: "Логер подій з буферизацією"
 */

 /* Біти групи подій (Event Group) згідно з варіантом 3 */
#define BIT_LOG_ACTIVE          ( 1UL << 0 )
#define BIT_REPORT_READY        ( 1UL << 1 )
#define BIT_LOG_OVERFLOW        ( 1UL << 2 )
#define ALL_SYSTEM_BITS         ( BIT_LOG_ACTIVE | BIT_REPORT_READY | BIT_LOG_OVERFLOW )

/* Розміри буферів у байтах */
#define RAW_STREAM_BUFFER_BYTES 64
#define REPORT_MSG_BUFFER_BYTES 256
#define MAX_REPORT_MSG_LEN      128

/* Періоди роботи задач */
#define PRODUCER_BURST_PERIOD_MS 180
#define LOGGER_BATCH_PERIOD_MS   420
#define REPORTER_PERIOD_MS       1500

/* Структура одного "сирого" запису (рівно 8 байтів) для передачі у Stream Buffer */
typedef struct {
    uint16_t usEventId;
    uint16_t usEventCode;
    uint32_t ulTimestamp;
} RawEventRecord_t;

/* Накопичена статистика для формування зведеного звіту */
typedef struct {
    uint32_t ulTotalSent;
    uint32_t ulTotalLogged;
    uint32_t ulOverflowCount;
    uint16_t usLastEventId;
} LogStats_t;

/* Дескриптори об'єктів FreeRTOS */
static StreamBufferHandle_t  xRawLogStreamBuffer = NULL;
static MessageBufferHandle_t xReportMsgBuffer = NULL;
static EventGroupHandle_t    xSystemEventGroup = NULL;
static SemaphoreHandle_t     xConsoleMutex = NULL;
static SemaphoreHandle_t     xStatsMutex = NULL;

static LogStats_t xStats = { 0, 0, 0, 0 };

/* Безпечний вивід у консоль */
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
 * ЗАДАЧА 1: EventProducerTask — генерує сирі події та пише байти у Stream Buffer
 * ========================================================================= */
static void vEventProducerTask(void* pvParameters)
{
    (void)pvParameters;
    uint16_t usNextId = 1;
    char buf[128];

    for (;;)
    {
        uint32_t ulBurstWritten = 0;
        uint32_t ulBurstDropped = 0;

        /* Генеруємо пачку з 3 сирих записів по 8 байтів кожен */
        for (int i = 0; i < 3; i++)
        {
            RawEventRecord_t xRec;
            xRec.usEventId = usNextId++;
            xRec.usEventCode = (uint16_t)(100 + (xRec.usEventId % 5));
            xRec.ulTimestamp = (uint32_t)xTaskGetTickCount();

            /* Неблокуючий запис байтів у Stream Buffer */
            size_t xBytesSent = xStreamBufferSend(xRawLogStreamBuffer,
                &xRec,
                sizeof(RawEventRecord_t),
                0);

            if (xBytesSent == sizeof(RawEventRecord_t))
            {
                ulBurstWritten++;
                xSemaphoreTake(xStatsMutex, portMAX_DELAY);
                xStats.ulTotalSent++;
                xStats.usLastEventId = xRec.usEventId;
                xSemaphoreGive(xStatsMutex);
            }
            else
            {
                ulBurstDropped++;
                xSemaphoreTake(xStatsMutex, portMAX_DELAY);
                xStats.ulOverflowCount++;
                xSemaphoreGive(xStatsMutex);
            }
        }

        if (ulBurstWritten > 0)
        {
            snprintf(buf, sizeof(buf),
                "[Producer] Wrote %lu raw records (%lu B) to stream (tick %lu)\n",
                (unsigned long)ulBurstWritten,
                (unsigned long)(ulBurstWritten * sizeof(RawEventRecord_t)),
                (unsigned long)xTaskGetTickCount());
            prvSafePrint(buf);

            /* Сигналізуємо в Event Group, що у потоці є активні події */
            xEventGroupSetBits(xSystemEventGroup, BIT_LOG_ACTIVE);
        }

        if (ulBurstDropped > 0)
        {
            snprintf(buf, sizeof(buf),
                "[Producer] Stream buffer FULL! Dropped %lu record(s) -> setting LOG_OVERFLOW\n",
                (unsigned long)ulBurstDropped);
            prvSafePrint(buf);

            /* Сигналізуємо про переповнення потокового буфера */
            xEventGroupSetBits(xSystemEventGroup, BIT_LOG_OVERFLOW);
        }

        vTaskDelay(pdMS_TO_TICKS(PRODUCER_BURST_PERIOD_MS));
    }
}

/* =========================================================================
 * ЗАДАЧА 2: StreamLoggerTask — читає байти пачками зі Stream Buffer та логує
 * ========================================================================= */
static void vStreamLoggerTask(void* pvParameters)
{
    (void)pvParameters;
    RawEventRecord_t xBatch[8];
    char buf[160];

    for (;;)
    {
        /* Читаємо всі доступні байти зі Stream Buffer (до 64 байтів за раз) */
        size_t xBytesRead = xStreamBufferReceive(xRawLogStreamBuffer,
            xBatch,
            sizeof(xBatch),
            pdMS_TO_TICKS(300));

        if (xBytesRead >= sizeof(RawEventRecord_t))
        {
            size_t xCount = xBytesRead / sizeof(RawEventRecord_t);

            xSemaphoreTake(xStatsMutex, portMAX_DELAY);
            xStats.ulTotalLogged += (uint32_t)xCount;
            xSemaphoreGive(xStatsMutex);

            snprintf(buf, sizeof(buf),
                "[StreamLogger] Drained batch: %lu records (%lu B) | IDs [%u..%u] at tick %lu\n",
                (unsigned long)xCount,
                (unsigned long)xBytesRead,
                xBatch[0].usEventId,
                xBatch[xCount - 1].usEventId,
                (unsigned long)xTaskGetTickCount());
            prvSafePrint(buf);
        }

        vTaskDelay(pdMS_TO_TICKS(LOGGER_BATCH_PERIOD_MS));
    }
}

/* =========================================================================
 * ЗАДАЧА 3: MsgReporterTask — формує зведені звіти та шле у Message Buffer
 * ========================================================================= */
static void vMsgReporterTask(void* pvParameters)
{
    (void)pvParameters;
    uint32_t ulReportSeq = 0;
    char pcReportMsg[MAX_REPORT_MSG_LEN];

    for (;;)
    {
        vTaskDelay(pdMS_TO_TICKS(REPORTER_PERIOD_MS));
        ulReportSeq++;

        xSemaphoreTake(xStatsMutex, portMAX_DELAY);
        LogStats_t xSnap = xStats;
        xSemaphoreGive(xStatsMutex);

        /* Формуємо дискретне повідомлення-звіт */
        int iLen = snprintf(pcReportMsg, sizeof(pcReportMsg),
            "SUMMARY #%lu | Sent: %lu | Logged: %lu | Overflows: %lu | LastID: %u",
            (unsigned long)ulReportSeq,
            (unsigned long)xSnap.ulTotalSent,
            (unsigned long)xSnap.ulTotalLogged,
            (unsigned long)xSnap.ulOverflowCount,
            xSnap.usLastEventId);

        if (iLen > 0)
        {
            size_t xSent = xMessageBufferSend(xReportMsgBuffer,
                pcReportMsg,
                (size_t)(iLen + 1),
                pdMS_TO_TICKS(100));
            if (xSent > 0)
            {
                /* Повідомляємо SupervisorTask через Event Group про готовність звіту */
                xEventGroupSetBits(xSystemEventGroup, BIT_REPORT_READY);
            }
        }
    }
}

/* =========================================================================
 * ЗАДАЧА 4: SupervisorTask — координує події через Event Group і читає звіти
 * ========================================================================= */
static void vSupervisorTask(void* pvParameters)
{
    (void)pvParameters;
    char pcRxReport[MAX_REPORT_MSG_LEN];
    char buf[192];

    for (;;)
    {
        /* Очікуємо будь-який із бітів: LOG_ACTIVE, REPORT_READY або LOG_OVERFLOW */
        EventBits_t uxBits = xEventGroupWaitBits(xSystemEventGroup,
            ALL_SYSTEM_BITS,
            pdTRUE,   /* Очистити спрацьовані біти при виході */
            pdFALSE,  /* Чекати БУДЬ-ЯКИЙ біт (OR) */
            pdMS_TO_TICKS(1000));

        if (uxBits & BIT_LOG_OVERFLOW)
        {
            snprintf(buf, sizeof(buf),
                "[Supervisor] ALERT: Event bit [LOG_OVERFLOW] detected at tick %lu!\n",
                (unsigned long)xTaskGetTickCount());
            prvSafePrint(buf);
        }

        if (uxBits & BIT_REPORT_READY)
        {
            /* Вичитуємо всі готові дискретні повідомлення з Message Buffer */
            size_t xRxLen = 0;
            while ((xRxLen = xMessageBufferReceive(xReportMsgBuffer,
                pcRxReport,
                sizeof(pcRxReport),
                0)) > 0)
            {
                snprintf(buf, sizeof(buf),
                    "\n>>> [Supervisor] Event [REPORT_READY] | Msg (%lu B): \"%s\" <<<\n\n",
                    (unsigned long)xRxLen,
                    pcRxReport);
                prvSafePrint(buf);
            }
        }
    }
}

/* =========================================================================
 * ТОЧКА ВХОДУ
 * ========================================================================= */
void main_blinky(void)
{
    printf("=== FreeRTOS Lab 6: Musaliamov Vladyslav (Variant 3 - Stream/Msg Buffers & EventGroups) ===\n");
    printf("StreamBuffer: %d B | MessageBuffer: %d B | EventBits: LOG_ACTIVE, REPORT_READY, LOG_OVERFLOW\n\n",
        RAW_STREAM_BUFFER_BYTES, REPORT_MSG_BUFFER_BYTES);
    fflush(stdout);

    xConsoleMutex = xSemaphoreCreateMutex();
    xStatsMutex = xSemaphoreCreateMutex();
    configASSERT(xConsoleMutex != NULL && xStatsMutex != NULL);

    /* Створення Stream Buffer (поріг спрацювання = 1 запис = 8 байтів) */
    xRawLogStreamBuffer = xStreamBufferCreate(RAW_STREAM_BUFFER_BYTES, sizeof(RawEventRecord_t));
    configASSERT(xRawLogStreamBuffer != NULL);

    /* Створення Message Buffer для цілісних зведених звітів */
    xReportMsgBuffer = xMessageBufferCreate(REPORT_MSG_BUFFER_BYTES);
    configASSERT(xReportMsgBuffer != NULL);

    /* Створення Event Group */
    xSystemEventGroup = xEventGroupCreate();
    configASSERT(xSystemEventGroup != NULL);

    /* Створення 4 задач згідно з варіантом 3 */
    xTaskCreate(vEventProducerTask, "Producer", 1024, NULL, 2, NULL);
    xTaskCreate(vStreamLoggerTask, "StreamLog", 1024, NULL, 2, NULL);
    xTaskCreate(vMsgReporterTask, "MsgReport", 1024, NULL, 2, NULL);
    xTaskCreate(vSupervisorTask, "Supervisor", 1024, NULL, 3, NULL);

    vTaskStartScheduler();

    for (;;);
}

void vBlinkyKeyboardInterruptHandler(int xKeyPress)
{
    (void)xKeyPress;
}