/**
  ******************************************************************************
  * @file    nor_flash.h
  * @brief   NOR Flash Driver - Low Level API for MX29LV640EB
  ******************************************************************************
  * 
  * Simple driver interface - caller manages sector allocation and indexes.
  * Based on old_EVC Tc2_Fla.c/h patterns.
  * 
  * USAGE:
  *   1. Call NOR_Flash_Init() once at startup
  *   2. Use NOR_Flash_Read/Write/EraseSector as needed
  *   3. Application layer manages which sector and offset to use
  * 
  ******************************************************************************
  */

#ifndef __NOR_FLASH_H__
#define __NOR_FLASH_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* ============================================================================
 *  FLASH CHIP CONFIGURATION - MX29LV640EB
 * ============================================================================ */

/**
 * @brief NOR Flash base address (FMC Bank 1, directly memory-mapped)
 */
#define NOR_FLASH_BASE_ADDRESS     0x60000000U

/**
 * @brief Size of each sector in bytes (64 KB)
 */
#define NOR_FLASH_SECTOR_SIZE      65536U

/**
 * @brief Total number of sectors in the flash chip
 * 
 * MX29LV640EB has 134 sectors:
 *   - 8 x 8KB boot sectors (we treat as sector 0)
 *   - 127 x 64KB main sectors
 * For simplicity, we use 64KB as standard sector size.
 */
#define NOR_FLASH_TOTAL_SECTORS    134U

/**
 * @brief Total flash size in bytes (8 MB)
 */
#define NOR_FLASH_TOTAL_SIZE       (8U * 1024U * 1024U)

/* ============================================================================
 *  SECTOR ALLOCATION - Define which sectors are used for what
 *  Modify these based on your application needs
 * ============================================================================ */

/**
 * @brief Sector allocation for MeldStruct records (40 bytes each)
 */
#define SECTOR_MELD_DATA           1

/**
 * @brief Sector allocation for SensorData records (16 bytes each)
 */
#define SECTOR_SENSOR_DATA         2

/* ============================================================================
 *  FLASH STATUS CODES
 * ============================================================================ */

#define NOR_STATUS_OK              0    /**< Operation successful */
#define NOR_STATUS_BUSY            1    /**< Flash is busy (programming) */
#define NOR_STATUS_ERASING         2    /**< Flash is busy (erasing) */
#define NOR_STATUS_TIMEOUT         5    /**< Operation timed out */
#define NOR_STATUS_ERROR           7    /**< Unspecified error */

/* ============================================================================
 *  DRIVER API FUNCTIONS
 * ============================================================================ */

/**
 * @brief Initialize the NOR flash driver
 * 
 * Configures FMC peripheral and GPIO pins for NOR flash access.
 * Must be called once before any other NOR functions.
 */
void NOR_Flash_Init(void);

/**
 * @brief Get the flash manufacturer ID
 * @return Manufacturer ID (0xC2 for Macronix/MX29LV640)
 */
uint8_t NOR_Flash_GetManufacturerID(void);

/**
 * @brief Get the flash device ID
 * @return Device ID (0xCB for MX29LV640EB)
 */
uint8_t NOR_Flash_GetDeviceID(void);

/**
 * @brief Erase a single sector
 * 
 * Erases entire sector to 0xFF. This is a BLOCKING call (~1 second).
 * 
 * @param sector Sector number (0 to NOR_FLASH_TOTAL_SECTORS-1)
 * @return NOR_STATUS_OK on success, error code otherwise
 */
uint8_t NOR_Flash_EraseSector(uint8_t sector);

/**
 * @brief Read data from flash
 * 
 * Reads data from specified sector and offset into destination buffer.
 * This is just a memcpy from memory-mapped flash.
 * 
 * @param dest      Destination buffer in RAM
 * @param sector    Sector number (0-133)
 * @param offset    Byte offset within sector (0-65535)
 * @param length    Number of bytes to read
 */
void NOR_Flash_Read(void *dest, uint8_t sector, uint16_t offset, uint16_t length);

/**
 * @brief Write data to flash
 * 
 * Writes data to specified sector and offset. Flash must be erased first!
 * NOR flash can only change bits from 1 to 0. To write new data over old,
 * you must erase the sector first.
 * 
 * @param sector    Sector number (0-133)
 * @param offset    Byte offset within sector (0-65535)
 * @param src       Source data pointer
 * @param length    Number of bytes to write
 * @return 0 = all bytes written successfully, >0 = number of bytes NOT written
 */
uint16_t NOR_Flash_Write(uint8_t sector, uint16_t offset, const void *src, uint16_t length);

/**
 * @brief Check if a flash region is empty (all 0xFF)
 * 
 * Useful for finding the next free slot in a sector.
 * 
 * @param sector    Sector number
 * @param offset    Starting offset
 * @param length    Number of bytes to check
 * @return 1 if all bytes are 0xFF (empty), 0 if any byte is not 0xFF
 */
uint8_t NOR_Flash_IsEmpty(uint8_t sector, uint16_t offset, uint16_t length);

/**
 * @brief Find the first empty record slot in a sector
 * 
 * Scans through the sector looking for the first empty (0xFF) slot.
 * Use this on startup to find where to resume writing.
 * 
 * @param sector       Sector number to scan
 * @param record_size  Size of each record in bytes
 * @param max_records  Maximum number of records that fit in sector
 * @return Index of first empty slot (0 to max_records-1), or max_records if full
 */
uint16_t NOR_Flash_FindNextFreeIndex(uint8_t sector, uint16_t record_size, uint16_t max_records);

/**
 * @brief Dump flash memory contents to UART for debugging
 * 
 * Prints a hex dump of flash contents with addresses and ASCII.
 * 
 * @param sector    Sector to dump
 * @param offset    Starting offset
 * @param length    Number of bytes to dump
 */
void NOR_Flash_MemoryDump(uint8_t sector, uint16_t offset, uint16_t length);

#ifdef __cplusplus
}
#endif

#endif /* __NOR_FLASH_H__ */
