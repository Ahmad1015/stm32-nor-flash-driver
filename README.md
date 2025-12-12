# STM32 NOR Flash Storage Driver

A modular, generic NOR flash storage driver for STM32 microcontrollers. Designed for storing multiple data structures in separate flash sectors with automatic index management.

![STM32L496ZG](https://img.shields.io/badge/MCU-STM32L496ZG-blue)
![MX29LV640EB](https://img.shields.io/badge/Flash-MX29LV640EB-green)
![License](https://img.shields.io/badge/License-MIT-yellow)

##  Table of Contents

- [Overview](#overview)
- [Hardware](#hardware)
- [Architecture](#architecture)
- [Why NOR Flash?](#why-nor-flash)
- [Key Concepts](#key-concepts)
- [API Reference](#api-reference)
- [Usage Example](#usage-example)
- [Memory Layout](#memory-layout)
- [Building](#building)

##  Overview

This project demonstrates how to:
- Interface an external NOR flash chip with STM32 via FMC (Flexible Memory Controller)
- Store multiple data structures of different sizes in separate sectors
- Implement append-only storage with sector scanning on startup
- Debug flash contents via UART memory dumps

##  Hardware

| Component | Description |
|-----------|-------------|
| **MCU** | STM32L496ZGT6 (Cortex-M4, 80MHz, 1MB Flash, 320KB RAM) |
| **NOR Flash** | MX29LV640EB (8MB, 134 sectors × 64KB, 8-bit data bus) |
| **Interface** | FMC Bank 1, Memory-mapped at 0x60000000 |
| **Debug** | UART1 @ 115200 baud |

### Pin Configuration

```
FMC Data Bus (D0-D7):  PD14, PD15, PD0, PD1, PE7, PE8, PE9, PE10
FMC Address (A0-A22): PF0-PF5, PF12-PF15, PG0-PG5, PD11-PD13, PE3-PE6
Control Signals:      PD4 (NOE), PD5 (NWE), PD7 (NE1)
```

##  Architecture

```
┌─────────────────────────────────────────────────────────────┐
│                    Application Layer                        │
│  (main.c - Defines structures, manages indexes)             │
├─────────────────────────────────────────────────────────────┤
│                    NOR Flash Driver                         │
│  (nor_flash.h/c - Read, Write, Erase, Scan)                │
├─────────────────────────────────────────────────────────────┤
│                    FMC Hardware Layer                       │
│  (Memory-mapped access at 0x60000000)                       │
└─────────────────────────────────────────────────────────────┘
```

### Project Structure

```
test/
├── Core/
│   ├── Inc/main.h
│   └── Src/main.c              # Application + test code
│
└── Drivers/
    └── NOR_Flash/
        ├── Inc/nor_flash.h     # Driver API
        └── Src/nor_flash.c     # Driver implementation
```

##  Why NOR Flash?

### NOR vs NAND Flash

| Feature | NOR Flash | NAND Flash |
|---------|-----------|------------|
| **Read Speed** | Fast (memory-mapped) | Slower (page-based) |
| **Random Access** | Yes (byte-level) | No (block-level) |
| **Execute in Place** | Yes | No |
| **Density** | Lower | Higher |
| **Cost per MB** | Higher | Lower |
| **Endurance** | 100K cycles | 10K-100K cycles |
| **Use Case** | Code storage, config data | Mass storage, files |

**Why we chose NOR:**
-  Direct memory-mapped access (simple code)
-  Byte-level read/write granularity
-  Perfect for structured data storage
-  No complex bad block management needed

##  Key Concepts

### 1. Flash Memory Behavior

**NOR flash can only change bits from 1 → 0.** To write new data, you must first erase the sector (sets all bits back to 1 = 0xFF).

```
Erased state:     0xFF = 11111111
After write 0x0F: 0x0F = 00001111  ✓ (bits changed 1→0)
Write 0xF0 again: FAIL! Can't change 0→1 without erase
```

### 2. Sector Erase Requirement

Unlike RAM, you cannot simply overwrite flash data. The typical workflow is:

```c
//  WRONG - This won't work!
NOR_Flash_Write(sector, 0, &data1, size);
NOR_Flash_Write(sector, 0, &data2, size);  // Corrupted!

//  CORRECT - Erase before rewriting
NOR_Flash_EraseSector(sector);
NOR_Flash_Write(sector, 0, &data2, size);  // Works!
```

### 3. Append-Only Storage Pattern

To avoid frequent erases (which are slow and wear out the flash), we use append-only storage:

```
Sector Layout:
┌──────────┬──────────┬──────────┬──────────┬─────────────┐
│ Record 0 │ Record 1 │ Record 2 │ Record 3 │ Empty (0xFF)│
└──────────┴──────────┴──────────┴──────────┴─────────────┘
                                              ↑
                                        Next write here
```

### 4. Startup Scan

On power-up, we scan the sector to find where we left off:

```c
// Find first empty slot by checking for 0xFF
for (i = 0; i < max_records; i++) {
    if (first 4 bytes of record[i] == 0xFFFFFFFF) {
        next_index = i;  // Found empty slot
        break;
    }
}
```

This approach:
- Survives power loss (no header to update)
- No wear on sector header bytes
- Simple and reliable

##  API Reference

### Initialization

```c
void NOR_Flash_Init(void);
```
Configures FMC and GPIO for NOR flash access. Call once at startup.

### Read/Write/Erase

```c
void NOR_Flash_Read(void *dest, uint8_t sector, uint16_t offset, uint16_t length);
uint16_t NOR_Flash_Write(uint8_t sector, uint16_t offset, const void *src, uint16_t length);
uint8_t NOR_Flash_EraseSector(uint8_t sector);
```

### Utilities

```c
uint8_t NOR_Flash_IsEmpty(uint8_t sector, uint16_t offset, uint16_t length);
uint16_t NOR_Flash_FindNextFreeIndex(uint8_t sector, uint16_t record_size, uint16_t max_records);
void NOR_Flash_MemoryDump(uint8_t sector, uint16_t offset, uint16_t length);
```

##  Usage Example

```c
// Define your data structures
typedef struct {
    uint32_t timestamp;
    int16_t temperature;
    uint16_t humidity;
    // ... 16 bytes total
} SensorData;

// Application manages its own index
static uint16_t sensor_index = 0;
#define SENSOR_SECTOR 2
#define SENSOR_SIZE sizeof(SensorData)
#define SENSOR_MAX (65536 / SENSOR_SIZE)

// On startup - find where we left off
void init(void) {
    NOR_Flash_Init();
    sensor_index = NOR_Flash_FindNextFreeIndex(SENSOR_SECTOR, SENSOR_SIZE, SENSOR_MAX);
}

// Save a record
void save_sensor(const SensorData *data) {
    if (sensor_index >= SENSOR_MAX) {
        NOR_Flash_EraseSector(SENSOR_SECTOR);
        sensor_index = 0;
    }
    NOR_Flash_Write(SENSOR_SECTOR, sensor_index * SENSOR_SIZE, data, SENSOR_SIZE);
    sensor_index++;
}
```

##  Memory Layout

```
NOR Flash (8MB) - MX29LV640EB
┌──────────────────────────────────────────────┐
│ Sector 0     (64KB) - Reserved/Parameters    │ 0x60000000
├──────────────────────────────────────────────┤
│ Sector 1     (64KB) - MeldStruct (40 bytes)  │ 0x60010000
│              Max: 1,638 records              │
├──────────────────────────────────────────────┤
│ Sector 2     (64KB) - SensorData (16 bytes)  │ 0x60020000
│              Max: 4,096 records              │
├──────────────────────────────────────────────┤
│ Sectors 3-133 - Available for expansion      │ 0x60030000+
└──────────────────────────────────────────────┘
```

##  Building

1. Open project in **STM32CubeIDE**
2. Ensure include path contains: `../Drivers/NOR_Flash/Inc`
3. Build: **Project → Build All**
4. Flash to target
5. Connect UART1 (115200 baud) to view output

##  License

MIT License - Feel free to use in your projects!

##  Contributing

Issues and PRs welcome!
