#include <Arduino.h>
#include <SPI.h>
#include <LoRa.h>
#include "radio.h"
#include "config.h"

bool radio_begin()
{
    // Tell the library which pins we use for chip-select, reset and DIO0.
    LoRa.setPins(PIN_LORA_NSS, PIN_LORA_RESET, PIN_LORA_DIO0);

    // begin() resets the module, checks its version register and sets the
    // frequency. It returns 0 if the module does not respond over SPI.
    if (!LoRa.begin(LORA_FREQUENCY_HZ)) {
        return false;
    }

    LoRa.setSpreadingFactor(LORA_SPREADING_FACTOR);
    LoRa.setSignalBandwidth(LORA_BANDWIDTH_HZ);
    LoRa.setCodingRate4(LORA_CODING_RATE_DENOM);
    LoRa.setSyncWord(LORA_SYNC_WORD);
    LoRa.setTxPower(LORA_TX_POWER_DBM);   // keep at the minimum that works
    LoRa.enableCrc();                      // radio-level CRC as well as our CRC-8
    return true;
}
