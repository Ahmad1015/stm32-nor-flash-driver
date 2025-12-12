/**
  ******************************************************************************
  * @file    nor_flash.c
  * @brief   NOR Flash Driver Implementation for MX29LV640EB
  ******************************************************************************
  * 
  * Low-level driver for NOR flash operations.
  * Handles FMC initialization, read, write, erase operations.
  * 
  * Based on old_EVC Tc2_Fla.c patterns with improvements.
  * 
  ******************************************************************************
  */

#include "nor_flash.h"
#include "main.h"
#include <string.h>
#include <stdio.h>

/* External UART handle for debug output (defined in main.c) */
extern UART_HandleTypeDef huart1;

/* ============================================================================
 *  PRIVATE DEFINES - Flash Command Codes
 * ============================================================================ */

/* Unlock addresses for command sequences (byte addressing) */
#define CMD_UNLOCK_ADDR_1          0x00AAA  /**< First unlock address */
#define CMD_UNLOCK_ADDR_2          0x00555  /**< Second unlock address */

/* Command codes */
#define CMD_UNLOCK_DATA_1          0xAA     /**< First unlock data */
#define CMD_UNLOCK_DATA_2          0x55     /**< Second unlock data */
#define CMD_RESET                  0xF0     /**< Reset to read mode */
#define CMD_AUTOSELECT             0x90     /**< Enter autoselect mode */
#define CMD_PROGRAM                0xA0     /**< Program byte command */
#define CMD_ERASE_SETUP            0x80     /**< Erase setup command */
#define CMD_SECTOR_ERASE           0x30     /**< Sector erase command */
#define CMD_CHIP_ERASE             0x10     /**< Chip erase command */

/* ============================================================================
 *  PRIVATE HELPER FUNCTIONS
 * ============================================================================ */

/**
 * @brief Print string to UART for debugging
 * @param msg Null-terminated string to print
 */
static void uart_print(const char *msg)
{
    HAL_UART_Transmit(&huart1, (uint8_t*)msg, strlen(msg), 1000);
}

/**
 * @brief Get flash status using toggle bit algorithm
 * 
 * Reads flash twice and checks for toggling bits to determine status.
 * This is how MX29LV640 indicates programming/erasing in progress.
 * 
 * Toggle bits:
 *   DQ6 (bit 6): Toggles during program/erase
 *   DQ5 (bit 5): Indicates timeout if set with DQ6 toggling
 *   DQ3 (bit 3): Set when sector erase timer has started
 *   DQ2 (bit 2): Toggles (different pattern) during erase
 * 
 * @param flash_ptr Pointer to any address in flash
 * @return Status code (NOR_STATUS_OK, NOR_STATUS_BUSY, etc.)
 */
static uint8_t flash_check_status(volatile uint8_t *flash_ptr)
{
    uint8_t read1, read2, toggle;
    
    /* Read flash twice to detect toggle bits */
    read1 = *flash_ptr;
    read2 = *flash_ptr;
    toggle = read1 ^ read2;  /* XOR shows which bits toggled */
    
    /* No toggling = flash is ready */
    if (toggle == 0) {
        return NOR_STATUS_OK;
    }
    
    /* DQ5 set + DQ6 toggling = timeout error */
    if ((read1 & 0x20) && (toggle & 0x40)) {
        return NOR_STATUS_TIMEOUT;
    }
    
    /* DQ6 toggling alone = programming in progress */
    if ((toggle & 0x40) && !(toggle & 0x04)) {
        return NOR_STATUS_BUSY;
    }
    
    /* DQ6 + DQ2 toggling + DQ3 set = erasing in progress */
    if ((toggle & 0x40) && (toggle & 0x04) && (read1 & 0x08)) {
        return NOR_STATUS_ERASING;
    }
    
    return NOR_STATUS_OK;
}

/**
 * @brief Issue reset command to flash
 * 
 * Returns flash to read mode. Call this after errors or autoselect.
 * 
 * @param flash_ptr Pointer to flash base
 */
static void flash_reset(volatile uint8_t *flash_ptr)
{
    *flash_ptr = CMD_RESET;
}

/**
 * @brief Calculate absolute address from sector and offset
 * 
 * Flash addressing: Base + (Sector << 16) + Offset
 * Each sector is 64KB = 0x10000 bytes.
 * 
 * @param sector Sector number (0-133)
 * @param offset Offset within sector (0-65535)
 * @return Absolute 32-bit address
 */
static uint32_t calculate_address(uint8_t sector, uint16_t offset)
{
    return NOR_FLASH_BASE_ADDRESS + ((uint32_t)sector << 16) + (uint32_t)offset;
}

/**
 * @brief Write a single byte to flash (internal)
 * 
 * Performs the unlock sequence and writes one byte.
 * Waits for programming to complete.
 * 
 * @param address Absolute flash address
 * @param data Byte to write
 * @return NOR_STATUS_OK on success, error code otherwise
 */
static uint8_t flash_write_single_byte(uint32_t address, uint8_t data)
{
    volatile uint8_t *flash_base = (uint8_t *)NOR_FLASH_BASE_ADDRESS;
    volatile uint8_t *dest = (uint8_t *)address;
    uint8_t status;
    
    /* Issue unlock and program command sequence */
    *(flash_base + CMD_UNLOCK_ADDR_1) = CMD_UNLOCK_DATA_1;  /* Unlock 1 */
    *(flash_base + CMD_UNLOCK_ADDR_2) = CMD_UNLOCK_DATA_2;  /* Unlock 2 */
    *(flash_base + CMD_UNLOCK_ADDR_1) = CMD_PROGRAM;        /* Program cmd */
    
    /* Write the data byte */
    *dest = data;
    
    /* Wait for programming to complete */
    do {
        status = flash_check_status(flash_base);
    } while (status == NOR_STATUS_BUSY);
    
    return status;
}

/* ============================================================================
 *  PUBLIC API IMPLEMENTATION
 * ============================================================================ */

void NOR_Flash_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    
    char msg[80];
    uart_print("\r\n[NOR Flash] Initializing driver...\r\n");
    
    /* ===== Enable peripheral clocks ===== */
    __HAL_RCC_FMC_CLK_ENABLE();    /* FMC peripheral */
    __HAL_RCC_GPIOD_CLK_ENABLE();  /* Port D - Data and control */
    __HAL_RCC_GPIOE_CLK_ENABLE();  /* Port E - Address and data */
    __HAL_RCC_GPIOF_CLK_ENABLE();  /* Port F - Address */
    __HAL_RCC_GPIOG_CLK_ENABLE();  /* Port G - Address and chip select */
    
    /* ===== Configure GPIOE pins for FMC ===== */
    /* PE3-PE6: Address lines A19-A22 */
    /* PE7-PE10: Data lines D4-D7 */
    GPIO_InitStruct.Pin = GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_6 |
                          GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    GPIO_InitStruct.Alternate = GPIO_AF12_FMC;
    HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);
    
    /* ===== Configure GPIOF pins for FMC ===== */
    /* PF0-PF5: Address lines A0-A5 */
    /* PF12-PF15: Address lines A6-A9 */
    GPIO_InitStruct.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3 |
                          GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_12 | GPIO_PIN_13 |
                          GPIO_PIN_14 | GPIO_PIN_15;
    HAL_GPIO_Init(GPIOF, &GPIO_InitStruct);
    
    /* ===== Configure GPIOG pins for FMC ===== */
    /* PG0-PG5: Address lines A10-A15 */
    /* PG9: Chip select NE2 (optional, for SRAM) */
    GPIO_InitStruct.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3 |
                          GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_9;
    HAL_GPIO_Init(GPIOG, &GPIO_InitStruct);
    
    /* ===== Configure GPIOD pins for FMC ===== */
    /* PD0-PD1: Data lines D2-D3 */
    /* PD4: Read enable (NOE) */
    /* PD5: Write enable (NWE) */
    /* PD7: Chip select NE1 */
    /* PD11-PD13: Address lines A16-A18 */
    /* PD14-PD15: Data lines D0-D1 */
    GPIO_InitStruct.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_4 | GPIO_PIN_5 |
                          GPIO_PIN_7 | GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13 |
                          GPIO_PIN_14 | GPIO_PIN_15;
    HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);
    
    /* ===== Configure FMC for NOR Flash (Bank 1) ===== */
    
    /* Disable bank first */
    FMC_Bank1_R->BTCR[0] = 0x00000000U;
    
    /* 
     * BCR1 - Bank Control Register:
     * Bit 0 (MBKEN) = 1: Memory bank enabled
     * Bit 1 (MUXEN) = 0: Address/data not multiplexed  
     * Bits 2-3 (MTYP) = 10: NOR Flash memory type
     * Bits 4-5 (MWID) = 00: 8-bit data bus width
     * Bit 6 (FACCEN) = 1: Flash access enabled
     * Bit 12 (WREN) = 1: Write operations enabled
     */
    FMC_Bank1_R->BTCR[0] = 0x00001049U;
    
    /*
     * BTR1 - Bank Timing Register:
     * Bits 0-3 (ADDSET) = 1: Address setup = 1 HCLK cycle
     * Bits 4-7 (ADDHLD) = 1: Address hold = 1 HCLK cycle
     * Bits 8-15 (DATAST) = 2: Data setup = 2 HCLK cycles
     */
    FMC_Bank1_R->BTCR[1] = 0x00000211U;
    
    /* Enable the bank */
    FMC_Bank1_R->BTCR[0] |= 0x00000001U;
    
    /* Read and display flash info */
    uint8_t manufacturer_id = NOR_Flash_GetManufacturerID();
    uint8_t device_id = NOR_Flash_GetDeviceID();
    
    sprintf(msg, "[NOR Flash] Manufacturer ID: 0x%02X\r\n", manufacturer_id);
    uart_print(msg);
    sprintf(msg, "[NOR Flash] Device ID: 0x%02X\r\n", device_id);
    uart_print(msg);
    sprintf(msg, "[NOR Flash] Total size: %u KB (%u sectors x 64KB)\r\n",
            (unsigned int)(NOR_FLASH_TOTAL_SIZE / 1024), NOR_FLASH_TOTAL_SECTORS);
    uart_print(msg);
    
    uart_print("[NOR Flash] Initialization complete\r\n");
}

uint8_t NOR_Flash_GetManufacturerID(void)
{
    volatile uint8_t *flash_base = (uint8_t *)NOR_FLASH_BASE_ADDRESS;
    uint8_t id;
    
    /* Enter autoselect mode */
    *(flash_base + CMD_UNLOCK_ADDR_1) = CMD_UNLOCK_DATA_1;
    *(flash_base + CMD_UNLOCK_ADDR_2) = CMD_UNLOCK_DATA_2;
    *(flash_base + CMD_UNLOCK_ADDR_1) = CMD_AUTOSELECT;
    
    /* Read manufacturer ID from address 0 */
    id = *flash_base;
    
    /* Return to read mode */
    flash_reset(flash_base);
    
    return id;
}

uint8_t NOR_Flash_GetDeviceID(void)
{
    volatile uint8_t *flash_base = (uint8_t *)NOR_FLASH_BASE_ADDRESS;
    uint8_t id;
    
    /* Enter autoselect mode */
    *(flash_base + CMD_UNLOCK_ADDR_1) = CMD_UNLOCK_DATA_1;
    *(flash_base + CMD_UNLOCK_ADDR_2) = CMD_UNLOCK_DATA_2;
    *(flash_base + CMD_UNLOCK_ADDR_1) = CMD_AUTOSELECT;
    
    /* Read device ID from address 2 (for 8-bit mode) */
    id = *(flash_base + 2);
    
    /* Return to read mode */
    flash_reset(flash_base);
    
    return id;
}

uint8_t NOR_Flash_EraseSector(uint8_t sector)
{
    volatile uint8_t *flash_base = (uint8_t *)NOR_FLASH_BASE_ADDRESS;
    uint32_t sector_offset = (uint32_t)sector << 16;
    uint8_t status;
    
    /* Issue sector erase command sequence */
    *(flash_base + CMD_UNLOCK_ADDR_1) = CMD_UNLOCK_DATA_1;  /* Unlock 1 */
    *(flash_base + CMD_UNLOCK_ADDR_2) = CMD_UNLOCK_DATA_2;  /* Unlock 2 */
    *(flash_base + CMD_UNLOCK_ADDR_1) = CMD_ERASE_SETUP;    /* Erase setup */
    *(flash_base + CMD_UNLOCK_ADDR_1) = CMD_UNLOCK_DATA_1;  /* Unlock 1 */
    *(flash_base + CMD_UNLOCK_ADDR_2) = CMD_UNLOCK_DATA_2;  /* Unlock 2 */
    *(flash_base + sector_offset) = CMD_SECTOR_ERASE;       /* Sector erase */
    
    /* Wait for erase to complete (can take up to 1 second) */
    do {
        HAL_Delay(50);  /* Don't poll too fast */
        status = flash_check_status(flash_base);
    } while (status == NOR_STATUS_ERASING || status == NOR_STATUS_BUSY);
    
    /* Reset on error */
    if (status != NOR_STATUS_OK) {
        flash_reset(flash_base);
    }
    
    return status;
}

void NOR_Flash_Read(void *dest, uint8_t sector, uint16_t offset, uint16_t length)
{
    volatile uint8_t *flash_base = (uint8_t *)NOR_FLASH_BASE_ADDRESS;
    uint32_t address = calculate_address(sector, offset);
    uint8_t *src = (uint8_t *)address;
    
    /* Ensure flash is in read mode */
    flash_reset(flash_base);
    
    /* Simple memory copy (flash is memory-mapped) */
    memcpy(dest, src, length);
}

uint16_t NOR_Flash_Write(uint8_t sector, uint16_t offset, const void *src, uint16_t length)
{
    volatile uint8_t *flash_base = (uint8_t *)NOR_FLASH_BASE_ADDRESS;
    uint32_t address = calculate_address(sector, offset);
    const uint8_t *data = (const uint8_t *)src;
    uint16_t bytes_written = 0;
    uint8_t status;
    
    /* Reset to ensure clean state */
    flash_reset(flash_base);
    
    /* Write each byte one at a time */
    for (uint16_t i = 0; i < length; i++) {
        status = flash_write_single_byte(address + i, data[i]);
        
        if (status != NOR_STATUS_OK) {
            /* Return number of bytes NOT written */
            return (length - bytes_written);
        }
        
        bytes_written++;
    }
    
    /* Return 0 on success (0 bytes remaining) */
    return 0;
}

uint8_t NOR_Flash_IsEmpty(uint8_t sector, uint16_t offset, uint16_t length)
{
    volatile uint8_t *flash_base = (uint8_t *)NOR_FLASH_BASE_ADDRESS;
    uint32_t address = calculate_address(sector, offset);
    uint8_t *ptr = (uint8_t *)address;
    
    /* Ensure read mode */
    flash_reset(flash_base);
    
    /* Check each byte for 0xFF */
    for (uint16_t i = 0; i < length; i++) {
        if (ptr[i] != 0xFF) {
            return 0;  /* Not empty */
        }
    }
    
    return 1;  /* All bytes are 0xFF = empty */
}

uint16_t NOR_Flash_FindNextFreeIndex(uint8_t sector, uint16_t record_size, uint16_t max_records)
{
    /* Scan through records to find first empty slot */
    for (uint16_t i = 0; i < max_records; i++) {
        uint16_t offset = i * record_size;
        
        /* Check first 4 bytes of record - if 0xFF, slot is empty */
        if (NOR_Flash_IsEmpty(sector, offset, 4)) {
            return i;
        }
    }
    
    /* All slots are full */
    return max_records;
}

void NOR_Flash_MemoryDump(uint8_t sector, uint16_t offset, uint16_t length)
{
    char line[80];
    uint8_t buffer[16];
    uint32_t base_address = calculate_address(sector, offset);
    
    uart_print("\r\n============ NOR FLASH MEMORY DUMP ============\r\n");
    sprintf(line, "Sector: %u, Offset: 0x%04X, Length: %u bytes\r\n\r\n",
            sector, offset, length);
    uart_print(line);
    
    /* Print header row */
    uart_print("Address    | 00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F | ASCII\r\n");
    uart_print("-----------+-------------------------------------------------+-----------------\r\n");
    
    /* Print each 16-byte row */
    for (uint16_t row_offset = 0; row_offset < length; row_offset += 16) {
        /* Read 16 bytes */
        uint16_t bytes_to_read = (length - row_offset) < 16 ? (length - row_offset) : 16;
        NOR_Flash_Read(buffer, sector, offset + row_offset, bytes_to_read);
        
        /* Print address */
        sprintf(line, "0x%08lX | ", base_address + row_offset);
        uart_print(line);
        
        /* Print hex bytes */
        for (uint16_t i = 0; i < 16; i++) {
            if (i < bytes_to_read) {
                sprintf(line, "%02X ", buffer[i]);
            } else {
                sprintf(line, "   ");
            }
            uart_print(line);
        }
        
        uart_print("| ");
        
        /* Print ASCII representation */
        for (uint16_t i = 0; i < bytes_to_read; i++) {
            char c = (buffer[i] >= 32 && buffer[i] < 127) ? buffer[i] : '.';
            sprintf(line, "%c", c);
            uart_print(line);
        }
        
        uart_print("\r\n");
    }
    
    uart_print("================================================\r\n");
}
