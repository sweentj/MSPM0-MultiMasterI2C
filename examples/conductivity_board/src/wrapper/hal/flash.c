#include "wrapper/hal/board_hal.h"
#include "config/board_config.h"
#include "config/project_config.h"
#include "FreeRTOS.h"
#include "task.h"

#include <string.h>

/* These symbols are reserved by project/mspm0l1116.lds. Firmware and all ISRs
 * run in bank0; these two pages are in bank1. Never link code into bank1
 * without revisiting the flash execution/interrupt policy. */
extern uint8_t __cb_storage_a__, __cb_storage_b__;
static bool flash_fault;

static uint32_t slot_address(unsigned slot)
{
    return (uint32_t) (uintptr_t) (slot == 0u
        ? &__cb_storage_a__ : &__cb_storage_b__);
}

static bool valid_range(unsigned slot, size_t offset, size_t length)
{
    return slot < 2u && length != 0u && (offset % 8u) == 0u &&
        (length % 8u) == 0u && offset <= CB_STORAGE_SLOT_BYTES &&
        length <= CB_STORAGE_SLOT_BYTES - offset;
}

static cb_status_t wait_done(void)
{
    uint32_t started = cb_time_ms();
    while ((FLASHCTL->GEN.STATCMD & FLASHCTL_STATCMD_CMDDONE_MASK) == 0u) {
        if ((uint32_t) (cb_time_ms() - started) >= 300u) {
            flash_fault = true; /* Don't issue another command into a hung IP. */
            return CB_TIMEOUT;
        }
        vTaskDelay(1u);
    }
    return CB_OK;
}

static cb_status_t blank_word(uint32_t address, bool *blank)
{
    if (flash_fault) { return CB_IO_ERROR; }
    DL_FlashCTL_executeClearStatus(FLASHCTL);
    DL_FlashCTL_blankVerify(FLASHCTL, address);
    cb_status_t result = wait_done();
    if (result != CB_OK) { return result; }
    DL_FLASHCTL_FAIL_TYPE failure = DL_FlashCTL_getFailureStatus(FLASHCTL);
    if (failure == DL_FLASHCTL_FAIL_TYPE_NO_FAILURE) { *blank = true; }
    else if (failure == DL_FLASHCTL_FAIL_TYPE_VERIFY_ERROR) { *blank = false; }
    else { return CB_IO_ERROR; }
    return CB_OK;
}

cb_status_t cb_flash_read(unsigned slot, size_t offset, void *data, size_t length)
{
    if (data == NULL || !valid_range(slot, offset, length)) {
        return CB_INVALID_ARGUMENT;
    }
    uint32_t address = slot_address(slot) + (uint32_t) offset;
    for (size_t i = 0u; i < length; i += 8u) {
        bool blank;
        cb_status_t result = blank_word(address + (uint32_t) i, &blank);
        if (result != CB_OK) { return result; }
        if (blank) { return CB_NOT_FOUND; }
    }
    /* Bypass ECC correction when scanning a potentially torn record. Reading
     * a torn ECC word through the corrected alias can raise an NMI. The journal
     * CRC and commit marker validate all bytes read through this raw alias. */
    const volatile uint8_t *raw = (const volatile uint8_t *)
        (uintptr_t) (address + 0x00400000u);
    for (size_t i = 0u; i < length; ++i) { ((uint8_t *) data)[i] = raw[i]; }
    return CB_OK;
}

cb_status_t cb_flash_erase(unsigned slot)
{
    if (slot >= 2u) { return CB_INVALID_ARGUMENT; }
    if (flash_fault) { return CB_IO_ERROR; }
    uint32_t address = slot_address(slot);
    DL_FlashCTL_executeClearStatus(FLASHCTL);
    DL_FlashCTL_unprotectSector(FLASHCTL, address, DL_FLASHCTL_REGION_SELECT_MAIN);
    DL_FlashCTL_eraseMemory(FLASHCTL, address, DL_FLASHCTL_COMMAND_SIZE_SECTOR);
    cb_status_t result = wait_done();
    if (result != CB_OK) { return result; }
    return DL_FlashCTL_getCommandStatus(FLASHCTL) == DL_FLASHCTL_COMMAND_STATUS_PASSED
        ? CB_OK : CB_IO_ERROR;
}

cb_status_t cb_flash_program(unsigned slot, size_t offset,
    const void *data, size_t length)
{
    if (data == NULL || !valid_range(slot, offset, length)) {
        return CB_INVALID_ARGUMENT;
    }
    if (flash_fault) { return CB_IO_ERROR; }
    uint32_t address = slot_address(slot) + (uint32_t) offset;
    for (size_t i = 0u; i < length; i += 8u) {
        bool blank;
        cb_status_t result = blank_word(address + (uint32_t) i, &blank);
        if (result != CB_OK) { return result; }
        if (!blank) { return CB_IO_ERROR; } /* Never program an ECC word twice. */
        uint32_t word[2];
        memcpy(word, (const uint8_t *) data + i, sizeof(word));
        DL_FlashCTL_executeClearStatus(FLASHCTL);
        DL_FlashCTL_unprotectSector(FLASHCTL, address + (uint32_t) i,
            DL_FLASHCTL_REGION_SELECT_MAIN);
        DL_FlashCTL_programMemory64WithECCGenerated(FLASHCTL,
            address + (uint32_t) i, word);
        result = wait_done();
        if (result != CB_OK) { return result; }
        if (DL_FlashCTL_getCommandStatus(FLASHCTL) !=
            DL_FLASHCTL_COMMAND_STATUS_PASSED) { return CB_IO_ERROR; }
    }
    return CB_OK;
}
