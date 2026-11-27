#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* FreeRTOS includes */
#include "FreeRTOS.h"
#include "task.h"

/* В офіційному API FreeRTOS функція має префікс pv (pointer to void).
 * Макрос нижче дозволяє використовувати назву з методички без помилки LNK2019 */
#define xTaskGetThreadLocalStoragePointer pvTaskGetThreadLocalStoragePointer

 /*
  * ЛАБОРАТОРНА РОБОТА №2: FreeRTOS TLS
  * Студент: Мусалямов Владислав
  * Варіант: 13 (Ntasks = 4, Mode = busy, Burst = 3, V1 = 1, V2 = 0, Base = 23200 cycles)
  */
#define VARIANT_IDX         13
#define NTASKS              4
#define BURST_B             3

#define TLS_V1_IDX          1   /* Слот V1 для task_context_t */
#define TLS_V2_IDX          0   /* Слот V2 для profile_t */

#define BASE_CYCLES         23200U
#define STEP_CYCLES         800U
#define TOTAL_ITERS         (10 * NTASKS + VARIANT_IDX) /* 53 ітерації */

typedef enum {
    MODE_DELAY = 0,
    MODE_BUSY = 1
} run_mode_t;

typedef struct {
    run_mode_t mode;
    uint8_t    burstMode;
    uint32_t   baseDelayMs;
    uint32_t   baseCycles;
    uint32_t   step;
} profile_t;

typedef struct {
    char     name[12];
    uint32_t iter;
    uint32_t checksum;
    uint32_t delayTicksOrCycles;
    uint32_t seed;
    char     lines[BURST_B][64];
    uint8_t  bcnt;
} task_context_t;

/* CRC-8 SAE J1850 (поліном 0x1D, початкове значення 0xFF, фінальний XOR 0xFF) */
static uint8_t crc8_sae_j1850(const uint8_t* data, size_t length)
{
    uint8_t crc = 0xFF;

    for (size_t i = 0; i < length; i++)
    {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++)
        {
            if (crc & 0x80)
                crc = (crc << 1) ^ 0x1D;
            else
                crc <<= 1;
        }
    }

    return crc ^ 0xFF;
}

/* Короткий цикл активного навантаження для режиму MODE_BUSY */
static void busy_loop(uint32_t cycles)
{
    for (volatile uint32_t c = 0; c < cycles; c++)
    {
        /* Busy cycles */
    }
}

/* Пакетний вивід буфера TLS */
static void burst_flush(task_context_t* ctx)
{
    if (ctx != NULL && ctx->bcnt > 0)
    {
        taskENTER_CRITICAL();
        for (uint8_t j = 0; j < ctx->bcnt; j++)
        {
            printf("%s", ctx->lines[j]);
        }
        fflush(stdout);
        taskEXIT_CRITICAL();

        ctx->bcnt = 0;
    }
}

static void vWorker(void* pvParameters)
{
    int i = (int)(uintptr_t)pvParameters;

    /* Виділення пам'яті в купі FreeRTOS під локальні структури задачі */
    task_context_t* ctx = (task_context_t*)pvPortMalloc(sizeof(task_context_t));
    profile_t* prof = (profile_t*)pvPortMalloc(sizeof(profile_t));

    configASSERT(ctx != NULL);
    configASSERT(prof != NULL);

    /* Ініціалізація контексту задачі */
    snprintf(ctx->name, sizeof(ctx->name), "T%02d_%d", VARIANT_IDX, i);
    ctx->iter = 0;
    ctx->checksum = 0;
    ctx->seed = 0xA5A50000U | (uint32_t)i;
    ctx->bcnt = 0;
    ctx->delayTicksOrCycles = BASE_CYCLES + (STEP_CYCLES * (uint32_t)i);

    /* Ініціалізація профілю виконання */
    prof->mode = MODE_BUSY;
    prof->burstMode = 1;
    prof->baseDelayMs = 0;
    prof->baseCycles = BASE_CYCLES;
    prof->step = STEP_CYCLES;

    /* Збереження вказівників у слоти TLS згідно з варіантом 13: V1 = 1, V2 = 0 */
    vTaskSetThreadLocalStoragePointer(NULL, TLS_V1_IDX, (void*)ctx);
    vTaskSetThreadLocalStoragePointer(NULL, TLS_V2_IDX, (void*)prof);

    /* Основний цикл роботи задачі (53 ітерації) */
    for (uint32_t it = 0; it < TOTAL_ITERS; it++)
    {
        task_context_t* c = (task_context_t*)xTaskGetThreadLocalStoragePointer(NULL, TLS_V1_IDX);
        profile_t* p = (profile_t*)xTaskGetThreadLocalStoragePointer(NULL, TLS_V2_IDX);

        c->iter++;

        uint32_t data_to_hash[2] = { c->iter, c->seed };
        c->checksum = (uint32_t)crc8_sae_j1850((const uint8_t*)data_to_hash, sizeof(data_to_hash));

        TickType_t curTick = xTaskGetTickCount();

        snprintf(c->lines[c->bcnt], sizeof(c->lines[c->bcnt]),
            "[Task %s] Tick: %5lu Iter: %2lu Sum: 0x%08X\n",
            c->name,
            (unsigned long)curTick,
            (unsigned long)c->iter,
            (unsigned int)c->checksum);
        c->bcnt++;

        /* Пакетний друк при накопиченні BURST_B (3) рядків */
        if (c->bcnt >= BURST_B)
        {
            burst_flush(c);
        }

        /* Виконання затримки або обчислювального навантаження */
        if (p->mode == MODE_DELAY)
        {
            vTaskDelay(pdMS_TO_TICKS(c->delayTicksOrCycles));
        }
        else
        {
            busy_loop(c->delayTicksOrCycles);
        }
    }

    /* Завершення задачі: вивід залишку буфера та звільнення пам'яті */
    task_context_t* final_ctx = (task_context_t*)xTaskGetThreadLocalStoragePointer(NULL, TLS_V1_IDX);
    profile_t* final_prof = (profile_t*)xTaskGetThreadLocalStoragePointer(NULL, TLS_V2_IDX);

    burst_flush(final_ctx);

    taskENTER_CRITICAL();
    printf("Task finished %s\n", final_ctx->name);
    fflush(stdout);
    taskEXIT_CRITICAL();

    vPortFree(final_ctx);
    vPortFree(final_prof);

    vTaskSetThreadLocalStoragePointer(NULL, TLS_V1_IDX, NULL);
    vTaskSetThreadLocalStoragePointer(NULL, TLS_V2_IDX, NULL);

    vTaskDelete(NULL);
}

void main_blinky(void)
{
    printf("=== FreeRTOS Lab 2: Musaliamov Vladyslav (Variant 13) TLS Started ===\n");
    fflush(stdout);

    for (int i = 0; i < NTASKS; ++i)
    {
        xTaskCreate(vWorker, "Task", 1024, (void*)(uintptr_t)i, 1, NULL);
    }

    vTaskStartScheduler();

    for (;;);
}

void vBlinkyKeyboardInterruptHandler(int xKeyPress)
{
    (void)xKeyPress;
}