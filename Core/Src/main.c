/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : NOR Flash Driver Test - Two Different Structures
  ******************************************************************************
  * 
  * This test demonstrates:
  *   1. Saving MeldStruct (40 bytes) to Sector 1
  *   2. Saving SensorData (16 bytes) to Sector 2
  *   3. Startup scan to find next free index
  *   4. Memory dump to verify storage
  * 
  ******************************************************************************
  */

/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "nor_flash.h"
#include <stdint.h>
#include <string.h>
#include <stdio.h>

/* ============================================================================
 *  TYPE DEFINITIONS - Two Different Structures
 * ============================================================================ */

/**
 * @brief MeldStruct - Event/Message record (40 bytes)
 * 
 * Used for storing events, alarms, and log messages.
 * Stored in Sector 1.
 */
#pragma pack(push, 1)
typedef struct {
    uint16_t order_number;       /*  2 bytes - Sequential order number */
    uint8_t  timestamp[6];       /*  6 bytes - UTC timestamp (YY,MM,DD,HH,MM,SS) */
    uint8_t  event_code;         /*  1 byte  - Event type code */
    char     info_text[21];      /* 21 bytes - Description (20 chars + null) */
    uint32_t associated_id;      /*  4 bytes - Related record ID */
    uint8_t  channel;            /*  1 byte  - Channel number */
    uint8_t  reserved;           /*  1 byte  - Reserved for alignment */
    uint16_t crc;                /*  2 bytes - CRC checksum */
} MeldStruct;                    /* Total: 40 bytes */
#pragma pack(pop)

/**
 * @brief SensorData - Sensor reading record (16 bytes)
 * 
 * Used for storing periodic sensor measurements.
 * Stored in Sector 2.
 */
#pragma pack(push, 1)
typedef struct {
    uint32_t timestamp;          /*  4 bytes - Unix timestamp */
    int16_t  temperature;        /*  2 bytes - Temperature in 0.1°C units */
    uint16_t humidity;           /*  2 bytes - Humidity in 0.1% units */
    uint16_t pressure;           /*  2 bytes - Pressure in hPa */
    uint16_t voltage;            /*  2 bytes - Battery voltage in mV */
    uint8_t  sensor_id;          /*  1 byte  - Which sensor */
    uint8_t  status_flags;       /*  1 byte  - Status bits */
    uint16_t crc;                /*  2 bytes - CRC checksum */
} SensorData;                    /* Total: 16 bytes */
#pragma pack(pop)

/* ============================================================================
 *  STORAGE CONFIGURATION
 * ============================================================================ */

/* MeldStruct storage - Sector 1 */
#define MELD_SECTOR              SECTOR_MELD_DATA
#define MELD_RECORD_SIZE         sizeof(MeldStruct)  /* 40 bytes */
#define MELD_MAX_RECORDS         (NOR_FLASH_SECTOR_SIZE / MELD_RECORD_SIZE)  /* 1638 */

/* SensorData storage - Sector 2 */
#define SENSOR_SECTOR            SECTOR_SENSOR_DATA
#define SENSOR_RECORD_SIZE       sizeof(SensorData)  /* 16 bytes */
#define SENSOR_MAX_RECORDS       (NOR_FLASH_SECTOR_SIZE / SENSOR_RECORD_SIZE)  /* 4096 */

/* ============================================================================
 *  GLOBAL VARIABLES - Runtime Index Tracking
 * ============================================================================ */

/* These indexes are loaded on startup and tracked in RAM during runtime */
static uint16_t g_meld_next_index = 0;      /**< Next free slot for MeldStruct */
static uint16_t g_sensor_next_index = 0;    /**< Next free slot for SensorData */

/* ============================================================================
 *  PRIVATE VARIABLES
 * ============================================================================ */

UART_HandleTypeDef huart1;

/* ============================================================================
 *  FUNCTION PROTOTYPES
 * ============================================================================ */

void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART1_UART_Init(void);

/* Application-level storage functions */
static void Storage_Init(void);
static uint8_t Storage_SaveMeld(const MeldStruct *record);
static uint8_t Storage_SaveSensor(const SensorData *record);

/* ============================================================================
 *  HELPER FUNCTIONS
 * ============================================================================ */

/**
 * @brief Print string to UART
 */
static void uart_print(const char *msg)
{
    HAL_UART_Transmit(&huart1, (uint8_t*)msg, strlen(msg), 1000);
}

/* ============================================================================
 *  APPLICATION LAYER - Storage Functions
 * ============================================================================ */

/**
 * @brief Initialize storage - scan flash to find next free indexes
 * 
 * Called once at startup. Scans both sectors to find where we left off.
 */
static void Storage_Init(void)
{
    char msg[80];
    
    uart_print("\r\n[Storage] Initializing application storage...\r\n");
    
    /* Find next free index for MeldStruct in Sector 1 */
    g_meld_next_index = NOR_Flash_FindNextFreeIndex(
        MELD_SECTOR, 
        MELD_RECORD_SIZE, 
        MELD_MAX_RECORDS
    );
    sprintf(msg, "[Storage] Meld: Found %u existing records (next index: %u)\r\n",
            g_meld_next_index, g_meld_next_index);
    uart_print(msg);
    
    /* Find next free index for SensorData in Sector 2 */
    g_sensor_next_index = NOR_Flash_FindNextFreeIndex(
        SENSOR_SECTOR, 
        SENSOR_RECORD_SIZE, 
        SENSOR_MAX_RECORDS
    );
    sprintf(msg, "[Storage] Sensor: Found %u existing records (next index: %u)\r\n",
            g_sensor_next_index, g_sensor_next_index);
    uart_print(msg);
    
    uart_print("[Storage] Initialization complete\r\n");
}

/**
 * @brief Save a MeldStruct record
 * 
 * Calculates offset from current index and writes to flash.
 * Increments the index for next write.
 * 
 * @param record Pointer to MeldStruct to save
 * @return 0 = success, 1 = sector full, 2 = write error
 */
static uint8_t Storage_SaveMeld(const MeldStruct *record)
{
    /* Check if sector is full */
    if (g_meld_next_index >= MELD_MAX_RECORDS) {
        return 1;  /* Sector full */
    }
    
    /* Calculate offset: index * record_size */
    uint16_t offset = g_meld_next_index * MELD_RECORD_SIZE;
    
    /* Write to flash */
    uint16_t result = NOR_Flash_Write(MELD_SECTOR, offset, record, MELD_RECORD_SIZE);
    
    if (result != 0) {
        return 2;  /* Write error */
    }
    
    /* Increment index for next write */
    g_meld_next_index++;
    
    return 0;  /* Success */
}

/**
 * @brief Save a SensorData record
 * 
 * Calculates offset from current index and writes to flash.
 * Increments the index for next write.
 * 
 * @param record Pointer to SensorData to save
 * @return 0 = success, 1 = sector full, 2 = write error
 */
static uint8_t Storage_SaveSensor(const SensorData *record)
{
    /* Check if sector is full */
    if (g_sensor_next_index >= SENSOR_MAX_RECORDS) {
        return 1;  /* Sector full */
    }
    
    /* Calculate offset: index * record_size */
    uint16_t offset = g_sensor_next_index * SENSOR_RECORD_SIZE;
    
    /* Write to flash */
    uint16_t result = NOR_Flash_Write(SENSOR_SECTOR, offset, record, SENSOR_RECORD_SIZE);
    
    if (result != 0) {
        return 2;  /* Write error */
    }
    
    /* Increment index for next write */
    g_sensor_next_index++;
    
    return 0;  /* Success */
}

/* ============================================================================
 *  TEST FUNCTIONS
 * ============================================================================ */

/**
 * @brief Create a test MeldStruct record
 */
static void create_test_meld(MeldStruct *record, uint16_t index)
{
    memset(record, 0, sizeof(MeldStruct));
    
    record->order_number = index + 1;
    record->timestamp[0] = 25;       /* Year 2025 */
    record->timestamp[1] = 12;       /* December */
    record->timestamp[2] = 12;       /* Day 12 */
    record->timestamp[3] = 18;       /* Hour */
    record->timestamp[4] = index % 60;  /* Minute */
    record->timestamp[5] = 0;        /* Second */
    record->event_code = (index % 10) + 1;
    sprintf(record->info_text, "MeldEvent_%04u", index);
    record->associated_id = 1000 + index;
    record->channel = (index % 4) + 1;
    record->reserved = 0;
    record->crc = 0xABCD + index;
}

/**
 * @brief Create a test SensorData record
 */
static void create_test_sensor(SensorData *record, uint16_t index)
{
    memset(record, 0, sizeof(SensorData));
    
    record->timestamp = 1702400000 + (index * 60);  /* Unix timestamp */
    record->temperature = 220 + (index % 50);       /* 22.0°C to 27.0°C */
    record->humidity = 450 + (index % 100);         /* 45.0% to 55.0% */
    record->pressure = 1013 + (index % 20);         /* 1013-1033 hPa */
    record->voltage = 3300 + (index % 100);         /* 3.3V to 3.4V */
    record->sensor_id = (index % 4) + 1;
    record->status_flags = 0x00;
    record->crc = 0x1234 + index;
}

/**
 * @brief Run the full test sequence
 */
static void run_test(void)
{
    char msg[100];
    MeldStruct meld_record;
    SensorData sensor_record;
    
    uart_print("\r\n");
    uart_print("##################################################\r\n");
    uart_print("#     NOR FLASH DRIVER TEST - TWO STRUCTURES     #\r\n");
    uart_print("##################################################\r\n\r\n");
    
    /* ===== Display structure sizes ===== */
    sprintf(msg, "MeldStruct size: %u bytes (max %u records/sector)\r\n",
            MELD_RECORD_SIZE, MELD_MAX_RECORDS);
    uart_print(msg);
    sprintf(msg, "SensorData size: %u bytes (max %u records/sector)\r\n\r\n",
            SENSOR_RECORD_SIZE, SENSOR_MAX_RECORDS);
    uart_print(msg);
    
    /* ===== Step 1: Erase both sectors ===== */
    uart_print("=== STEP 1: Erasing sectors ===\r\n");
    
    uart_print("  Erasing Sector 1 (Meld)...");
    if (NOR_Flash_EraseSector(MELD_SECTOR) == NOR_STATUS_OK) {
        uart_print(" OK\r\n");
    } else {
        uart_print(" FAILED!\r\n");
    }
    
    uart_print("  Erasing Sector 2 (Sensor)...");
    if (NOR_Flash_EraseSector(SENSOR_SECTOR) == NOR_STATUS_OK) {
        uart_print(" OK\r\n");
    } else {
        uart_print(" FAILED!\r\n");
    }
    
    /* Reset indexes after erase */
    g_meld_next_index = 0;
    g_sensor_next_index = 0;
    
    /* ===== Step 2: Write test records ===== */
    uart_print("\r\n=== STEP 2: Writing test records ===\r\n");
    
    /* Write 10 MeldStruct records */
    uart_print("  Writing 10 MeldStruct records to Sector 1...\r\n");
    for (uint16_t i = 0; i < 10; i++) {
        create_test_meld(&meld_record, i);
        uint8_t result = Storage_SaveMeld(&meld_record);
        if (result != 0) {
            sprintf(msg, "    ERROR writing Meld record %u (code %u)\r\n", i, result);
            uart_print(msg);
            break;
        }
    }
    sprintf(msg, "    Done. Meld records saved: %u\r\n", g_meld_next_index);
    uart_print(msg);
    
    /* Write 20 SensorData records */
    uart_print("  Writing 20 SensorData records to Sector 2...\r\n");
    for (uint16_t i = 0; i < 20; i++) {
        create_test_sensor(&sensor_record, i);
        uint8_t result = Storage_SaveSensor(&sensor_record);
        if (result != 0) {
            sprintf(msg, "    ERROR writing Sensor record %u (code %u)\r\n", i, result);
            uart_print(msg);
            break;
        }
    }
    sprintf(msg, "    Done. Sensor records saved: %u\r\n", g_sensor_next_index);
    uart_print(msg);
    
    /* ===== Step 3: Memory dump ===== */
    uart_print("\r\n=== STEP 3: Memory dump (first 512 bytes of each sector) ===\r\n");
    
    uart_print("\r\n--- SECTOR 1 (MeldStruct, 40 bytes each) ---\r\n");
    NOR_Flash_MemoryDump(MELD_SECTOR, 0, 512);
    
    uart_print("\r\n--- SECTOR 2 (SensorData, 16 bytes each) ---\r\n");
    NOR_Flash_MemoryDump(SENSOR_SECTOR, 0, 352);  /* 22 records * 16 bytes = 352 */
    
    /* ===== Step 4: Read back and verify ===== */
    uart_print("\r\n=== STEP 4: Read back verification ===\r\n");
    
    /* Read first and last Meld record */
    MeldStruct read_meld;
    NOR_Flash_Read(&read_meld, MELD_SECTOR, 0, MELD_RECORD_SIZE);
    sprintf(msg, "  Meld[0]: order=%u, event=%u, info=\"%s\"\r\n",
            read_meld.order_number, read_meld.event_code, read_meld.info_text);
    uart_print(msg);
    
    NOR_Flash_Read(&read_meld, MELD_SECTOR, 9 * MELD_RECORD_SIZE, MELD_RECORD_SIZE);
    sprintf(msg, "  Meld[9]: order=%u, event=%u, info=\"%s\"\r\n",
            read_meld.order_number, read_meld.event_code, read_meld.info_text);
    uart_print(msg);
    
    /* Read first and last Sensor record */
    SensorData read_sensor;
    NOR_Flash_Read(&read_sensor, SENSOR_SECTOR, 0, SENSOR_RECORD_SIZE);
    sprintf(msg, "  Sensor[0]: temp=%d.%d°C, humidity=%u.%u%%, id=%u\r\n",
            read_sensor.temperature / 10, read_sensor.temperature % 10,
            read_sensor.humidity / 10, read_sensor.humidity % 10,
            read_sensor.sensor_id);
    uart_print(msg);
    
    NOR_Flash_Read(&read_sensor, SENSOR_SECTOR, 19 * SENSOR_RECORD_SIZE, SENSOR_RECORD_SIZE);
    sprintf(msg, "  Sensor[19]: temp=%d.%d°C, humidity=%u.%u%%, id=%u\r\n",
            read_sensor.temperature / 10, read_sensor.temperature % 10,
            read_sensor.humidity / 10, read_sensor.humidity % 10,
            read_sensor.sensor_id);
    uart_print(msg);
    
    /* ===== Summary ===== */
    uart_print("\r\n##################################################\r\n");
    uart_print("#                 TEST COMPLETE                  #\r\n");
    uart_print("##################################################\r\n");
    sprintf(msg, "  Sector 1: %u MeldStruct records (%u bytes used)\r\n",
            g_meld_next_index, g_meld_next_index * MELD_RECORD_SIZE);
    uart_print(msg);
    sprintf(msg, "  Sector 2: %u SensorData records (%u bytes used)\r\n",
            g_sensor_next_index, g_sensor_next_index * SENSOR_RECORD_SIZE);
    uart_print(msg);
    uart_print("##################################################\r\n");
}

/* ============================================================================
 *  MAIN
 * ============================================================================ */

int main(void)
{
    /* MCU Configuration */
    HAL_Init();
    SystemClock_Config();
    
    /* Initialize peripherals */
    MX_GPIO_Init();
    MX_USART1_UART_Init();
    
    /* Startup message */
    uart_print("\r\n\r\n");
    uart_print("*****************************************\r\n");
    uart_print("*  STM32L496 NOR Flash Driver Test      *\r\n");
    uart_print("*  Two Structures, Two Sectors          *\r\n");
    uart_print("*  UART1: 115200 baud                   *\r\n");
    uart_print("*****************************************\r\n");
    
    /* Wait for terminal to be ready */
    HAL_Delay(500);
    
    /* Initialize NOR flash driver */
    NOR_Flash_Init();
    
    /* Initialize application storage (scan for existing records) */
    Storage_Init();
    
    /* Run the test */
    run_test();
    
    /* Main loop - idle */
    while (1)
    {
        HAL_Delay(1000);
    }
}

/* ============================================================================
 *  SYSTEM CONFIGURATION
 * ============================================================================ */

void SystemClock_Config(void)
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};
    
    if (HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1) != HAL_OK) {
        Error_Handler();
    }
    
    RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_MSI;
    RCC_OscInitStruct.MSIState = RCC_MSI_ON;
    RCC_OscInitStruct.MSICalibrationValue = 0;
    RCC_OscInitStruct.MSIClockRange = RCC_MSIRANGE_6;
    RCC_OscInitStruct.PLL.PLLState = RCC_PLL_NONE;
    if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) {
        Error_Handler();
    }
    
    RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                                  RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_MSI;
    RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;
    
    if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK) {
        Error_Handler();
    }
}

static void MX_USART1_UART_Init(void)
{
    huart1.Instance = USART1;
    huart1.Init.BaudRate = 115200;
    huart1.Init.WordLength = UART_WORDLENGTH_8B;
    huart1.Init.StopBits = UART_STOPBITS_1;
    huart1.Init.Parity = UART_PARITY_NONE;
    huart1.Init.Mode = UART_MODE_TX_RX;
    huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart1.Init.OverSampling = UART_OVERSAMPLING_16;
    huart1.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
    huart1.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
    if (HAL_UART_Init(&huart1) != HAL_OK) {
        Error_Handler();
    }
}

static void MX_GPIO_Init(void)
{
    __HAL_RCC_GPIOB_CLK_ENABLE();
}

void Error_Handler(void)
{
    __disable_irq();
    while (1) {}
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
}
#endif
