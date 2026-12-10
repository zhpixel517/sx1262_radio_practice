#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "driver/spi_common.h"
#include "driver/spi_master.h"
#include "hal/gpio_types.h"
#include "driver/gpio.h"
#include "hal/spi_types.h"
#include "esp_err.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/projdefs.h"
#include "freertos/task.h"

#define READ_REGISTER_HEADER_LEN 4  // see table 13.2.2
#define WRITE_REGISTER_HEADER_LEN 3 // see table 13.2.1

#define VERBOSE 0

#include "sx1262_driver.h"

esp_err_t radio_wait_ready(int32_t timeout)
{
    int64_t t0 = esp_timer_get_time();

    while (gpio_get_level(PIN_BUSY) != 0)
    {
        int64_t elapsed = esp_timer_get_time() - t0;
        if (elapsed > timeout)
        {
            return ESP_ERR_TIMEOUT;
        }
    }

    if (VERBOSE) printf("BUSY low after %lld us\n", esp_timer_get_time() - t0);
    return ESP_OK;
}

esp_err_t send_command(spi_device_handle_t device_handle,
                       const char *command_name,
                       const uint8_t *tx,
                       size_t tx_len,
                       uint8_t *rx,
                       int32_t timeout)
{
    if (VERBOSE) printf("Sending SPI command: %s\n", command_name);

    spi_transaction_t transaction = {
        .length = tx_len * 8,
        .tx_buffer = tx,
        .rx_buffer = rx};

    ESP_ERROR_CHECK(radio_wait_ready(timeout)); // always wait for ready before sending
    ESP_ERROR_CHECK(spi_device_transmit(device_handle, &transaction));

    if (rx != NULL && VERBOSE == 1) // result array can be optional i guess
    {

        for (int i = 0; i < tx_len; i++)
        {
            printf("tx ");
            printf("%02X", tx[i]);
            printf("   rx ");
            printf("%02X", rx[i]);
            printf("\n");
        }
        printf("\n");
    }

    ESP_ERROR_CHECK(radio_wait_ready(timeout)); // always wait for ready before sending

    return ESP_OK;
}

// sx1262 driver commands

void sx1262_cmd_get_status(spi_device_handle_t radio)
{
    uint8_t tx[2] = {GET_STATUS, NO_OP};
    uint8_t rx[2] = {0x00, 0x00};

    ESP_ERROR_CHECK(send_command(radio, "GetStatus", tx, sizeof(tx), rx, 10000));
}

void sx1262_cmd_get_device_errors(spi_device_handle_t radio)
{
    uint8_t tx[4] = {GET_DEVICE_ERRORS, NO_OP, NO_OP, NO_OP};
    uint8_t rx[4] = {0x00, 0x00, 0x00, 0x00};

    ESP_ERROR_CHECK(send_command(radio, "GET DEVICE ERRORS", tx, sizeof(tx), rx, 10000));
}

void sx1262_cmd_clear_device_errors(spi_device_handle_t radio)
{
    uint8_t tx[3] = {CLEAR_DEVICE_ERRORS, NO_OP, NO_OP};
    uint8_t rx[3] = {0x00, 0x00, 0x00};

    ESP_ERROR_CHECK(send_command(radio, "clear device errors", tx, sizeof(tx), rx, 10000));
}

void sx1262_cmd_set_dio3_as_tcxo_ctrl(spi_device_handle_t radio, uint8_t tcxo_voltage)
{
    uint32_t delay = TCXO_TIMETOUT_US * 64 / 1000; // 5000 us -> 320 ticks. we have 64khz oscillator. 1/64 of a millisecond is 1 ticke
    // i need to split this number across 3 different bytes to fit inside the spi transaction
    uint8_t delay_high = (delay >> 16) & 0xFF;
    uint8_t delay_mid = (delay >> 8) & 0xFF;
    uint8_t delay_low = delay & 0xFF;

    uint8_t tx[5] = {SET_DIO3_AS_TCXO_CTRL, tcxo_voltage, delay_high, delay_mid, delay_low};
    uint8_t rx[5] = {0x00, 0x00, 0x00, 0x00, 0x00};

    ESP_ERROR_CHECK(send_command(radio, "SetDIO3AsTCXOCtrl", tx, sizeof(tx), rx, 10000));
}

void sx1262_cmd_calibrate(spi_device_handle_t radio)
{
    uint8_t tx[2] = {CALIBRATE, 0b01111111}; // calibrate everything. leave the last as 0
    uint8_t rx[2] = {0x00, 0x00};

    ESP_ERROR_CHECK(send_command(radio, "CALIBRATE", tx, sizeof(tx), rx, 10000));
}

esp_err_t sx1262_cmd_read_register(spi_device_handle_t radio, uint16_t register_addr, uint8_t *rx, size_t rx_len)
{
    printf("Read register 0x%04X\n", register_addr);
    uint8_t addr_high = (register_addr >> 8) & 0xFF;
    uint8_t addr_low = register_addr & 0xFF;

    // start reading the results from the spi  transaction from bit 4 because this function on the sx1262
    // returns the data after a bunch of status bytes.
    // 13.2.2

    uint8_t tx[rx_len + READ_REGISTER_HEADER_LEN];
    tx[0] = READ_REGISTER; // only send the starting address once
    tx[1] = addr_high;
    tx[2] = addr_low;
    for (size_t i = WRITE_REGISTER_HEADER_LEN; i < sizeof(tx); i++)
    {
        tx[i] = NO_OP;
    } // fill everything after opcode + address with NO_OP
    uint8_t rx_temp[rx_len + READ_REGISTER_HEADER_LEN];

    esp_err_t if_err = send_command(radio, "ReadRegister", tx, sizeof(tx), rx_temp, 10000);

    // dest, source, len
    if (if_err == ESP_OK)
    {
        memcpy(rx, &rx_temp[4], rx_len);
    } // notice the index 4 here!

    return if_err;
}

esp_err_t sx1262_cmd_write_register(spi_device_handle_t radio, uint16_t register_addr, const uint8_t *data, size_t tx_len)
{

    printf("Write register 0x%04X\n", register_addr);
    uint8_t addr_high = (register_addr >> 8) & 0xFF;
    uint8_t addr_low = register_addr & 0xFF;

    // I am going to construct tx manually here and insert what the user passed in after the opcode + address.
    // the opcode + address for this write register function will always be 3, same as read_register.
    uint8_t write_tx[WRITE_REGISTER_HEADER_LEN + tx_len];
    write_tx[0] = WRITE_REGISTER;
    write_tx[1] = addr_high;
    write_tx[2] = addr_low;

    // dest, source, len
    memcpy(&write_tx[WRITE_REGISTER_HEADER_LEN], data, tx_len);

    esp_err_t if_err = send_command(radio, "WriteRegister", write_tx, sizeof(write_tx), NULL, 10000);

    return if_err;
}

esp_err_t sx1262_cmd_set_standby(spi_device_handle_t radio, uint8_t standby_config)
{
    if(standby_config != 1 && standby_config != 0) return ESP_ERR_INVALID_ARG;
    
    // set standby 
    uint8_t tx[2] = {SET_STANDBY, standby_config}; // 0 here means STDBY_RC mode, using the RC13M clock, 1 uses TCXO
    uint8_t rx[2] = {0x00, 0x00};

    esp_err_t if_err = send_command(radio, "SetStandBy", tx, sizeof(tx), rx, 10000);
    return if_err;
}

void sx1262_cmd_set_packet_type(spi_device_handle_t radio, uint8_t type)
{
    // set packet type
    uint8_t tx[2] = {SET_PACKET_TYPE, type}; // 0x01 means LoRa, see table 13-38
    uint8_t rx[2] = {0x00, 0x00};

    ESP_ERROR_CHECK(send_command(radio, "set packet type", tx, sizeof(tx), rx, 10000));
}

void sx1262_cmd_set_rf_frequency(spi_device_handle_t radio, uint64_t frequency_mhz)
{
    // set rf frequency
    // frequency = RFfreq * F_XTAL / 2^25
    // RFfreq = frequency * 2^25 / F_XTAL
    // F_XTAL is the frequency of the chip's crystal reference.
    uint32_t fxosc_mhz = 32;                                     // * 1000 * 1000
    uint64_t rf_freq = frequency_mhz * (1ULL << 25) / fxosc_mhz; // 1 << 25 is the same as 2^25

    // ^^ this only works for whole MHZ. for 915.125 mhz we have to switch to hertz later

    // new thing I learned: C works out the right hand side using the types on the right hand side, and only converts to
    // uint64_t when it stores the result.
    // printf("%02llX\n", rf_freq);

    uint8_t rf_freq_first_byte = (rf_freq >> 24) & 0xFF;
    uint8_t rf_freq_second_byte = (rf_freq >> 16) & 0xFF;
    uint8_t rf_freq_third_byte = (rf_freq >> 8) & 0xFF;
    uint8_t rf_freq_last_byte = (rf_freq) & 0xFF;

    uint8_t tx[5] = {SET_RF_FREQUENCY, rf_freq_first_byte, rf_freq_second_byte, rf_freq_third_byte, rf_freq_last_byte};
    uint8_t rx[5] = {0x00, 0x00, 0x00, 0x00, 0x00};
    ESP_ERROR_CHECK(send_command(radio, "set rf frequency", tx, sizeof(tx), rx, 10000));
}

void sx1262_cmd_calibrate_image(spi_device_handle_t radio)
{
    // calibrate image
    // see 9.2.1

    uint8_t tx[3] = {CALIBRATE_IMAGE, 0xE1, 0xE9}; // image calibration defaults for the 902-928 band
    uint8_t rx[3] = {0x00, 0x00, 0x00};

    ESP_ERROR_CHECK(send_command(radio, "Calibrate Image", tx, sizeof(tx), rx, 10000));
}

void sx1262_cmd_pa_config(spi_device_handle_t radio, uint8_t pa_duty_cycle, uint8_t hp_max)
{
    const uint8_t device_sel = 0x00; // set to 0 for sx1262

    // set pa config. (power amplifier)
    // 0: Opcode, 1: paDutyCycle, 2: hpMax, 3: deviceSel (set to 0 for sx1262), 4: paLut (reserved and always 0x01)

    // paDutyCycle set to 0x02 is +14 dBm. !!! SHOULD NEVER BE HIGHER THAN 0x04
    uint8_t tx[5] = {SET_PA_CONFIG, pa_duty_cycle, hp_max, device_sel, 0x01};
    uint8_t rx[5] = {0x00, 0x00, 0x00, 0x00, 0x00};
    // see table 13-21: PA Operating Modes with Optimal Settings

    ESP_ERROR_CHECK(send_command(radio, "Set Power amplifier config", tx, sizeof(tx), rx, 10000));
}

void sx1262_cmd_set_tx_params(spi_device_handle_t radio, int8_t power, uint8_t ramp_time)
{
    // set tx params, 13.4.4
    // dBm here needs to be +22 according to table 13-21, this pa config configuration I am using requires it. (value is 0x16)
    // rampTime 0x04 is 200 micro seconds
    uint8_t tx[3] = {SET_TX_PARAMS, power, ramp_time}; // I set power to 0x00 to make it quieter, less power
    uint8_t rx[3] = {0x00, 0x00, 0x00};

    ESP_ERROR_CHECK(send_command(radio, "set tx params", tx, sizeof(tx), rx, 10000));
}

void sx1262_cmd_set_modulation_params(spi_device_handle_t radio, uint8_t spread_factor, uint8_t bandwidth, uint8_t coding_rate, uint8_t low_data_rate_optimize_enabled)
{
    // set modulation params 13.4.5
    // both boards must use the same values to hear each other
    // spreading factor, bandwidth, coding rate, LowDataRateOptimize

    // see tables 13-47 to 13-50 for hex definitions needed here

    uint8_t tx[8] = {SET_MODULATION_PARAMS, spread_factor, bandwidth, coding_rate, low_data_rate_optimize_enabled, 0x00, 0x00, 0x00};
    uint8_t rx[8] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

    ESP_ERROR_CHECK(send_command(radio, "set modulation params", tx, sizeof(tx), rx, 10000));
}

void sx1262_cmd_set_packet_params(spi_device_handle_t radio, uint16_t preamble_length, uint8_t header_type, uint8_t payload_length, uint8_t crc_type, uint8_t invert_iq)
{
    // set packet params 13.4.6
    // preamble length, header type, payload length, CRC, IQ
    // tables 13-66 to 13-70

    uint8_t pr_len_high = (preamble_length >> 8) & 0xFF;
    uint8_t pr_len_low = (preamble_length) & 0xFF;

    uint8_t tx[10] = {SET_PACKET_PARAMS, pr_len_high, pr_len_low, header_type, payload_length, crc_type, invert_iq, 0x00, 0x00, 0x00};
    uint8_t rx[10] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

    ESP_ERROR_CHECK(send_command(radio, "set packet params", tx, sizeof(tx), rx, 10000));
}

void sx1262_cmd_set_dio2_as_rf_switch_ctrl(spi_device_handle_t radio)
{
    uint8_t tx[2] = {SET_DIO2_AS_RF_SWITCH_CTRL, 0x01}; // enable
    uint8_t rx[2] = {0x00, 0x00};

    ESP_ERROR_CHECK(send_command(radio, "set dio2 as rf switch ctrl", tx, sizeof(tx), rx, 10000));
}

esp_err_t sx1262_cmd_write_buffer(spi_device_handle_t radio, uint8_t start_offset, uint8_t *data, size_t length)
{
    if (length > 255)
        return ESP_ERR_INVALID_SIZE;

    size_t spi_transaction_len = 2 + length; // opcode, start offset, then data. see table 13-26

    uint8_t tx[spi_transaction_len];
    tx[0] = WRITE_BUFFER;
    tx[1] = start_offset;

    // dest, source, len
    // start copying at index 2
    memcpy(&tx[2], data, length);
    esp_err_t if_err = send_command(radio, "write buffer", tx, sizeof(tx), NULL, 10000);
    return if_err;
}

// set the irq register bit masks 
// the irqmask controls which bits are even recorded at all.
// I have left the dio2 and dio3 mask options avaiable, but I will not use those for the received packet interrupt, they are both being used. 
// Dio1 will take care of this. setting the dio1_mask will control which bit flags will actually cause dio1 to be raised high.

// dio1 will be raised if an event is triggered where its flag is set in irqMask AND dioxMask
esp_err_t sx1262_cmd_set_dio_irq_params(spi_device_handle_t radio, uint16_t irq_mask, uint16_t dio1_mask, uint16_t dio2_mask, uint16_t dio3_mask)
{
    uint8_t irq_mask_high = (irq_mask >> 8) & 0xFF;
    uint8_t irq_mask_low = irq_mask & 0xFF;

    uint8_t dio1_mask_high = (dio1_mask >> 8) & 0xFF;
    uint8_t dio1_mask_low = dio1_mask & 0xFF;

    uint8_t dio2_mask_high = (dio2_mask >> 8) & 0xFF;
    uint8_t dio2_mask_low = dio2_mask & 0xFF;

    uint8_t dio3_mask_high = (dio3_mask >> 8) & 0xFF;
    uint8_t dio3_mask_low = dio3_mask & 0xFF;

    uint8_t tx[9] = {SET_DIO_IRQ_PARAMS, irq_mask_high, irq_mask_low, dio1_mask_high, dio1_mask_low, dio2_mask_high, dio2_mask_low, dio3_mask_high, dio3_mask_low};

    esp_err_t if_err = send_command(radio, "set dio irq params", tx, sizeof(tx), NULL, 10000);
    return if_err;
}

// set the data buffer base address, init to 0x00 by default
// see 7.4
esp_err_t sx1262_cmd_set_buffer_base_address(spi_device_handle_t radio, uint8_t tx_base_address, uint8_t rx_base_address)
{

    uint8_t tx[3] = {SET_BUFFER_BASE_ADDRESS, tx_base_address, rx_base_address};

    esp_err_t if_err = send_command(radio, "set default buffer base address", tx, sizeof(tx), NULL, 10000);
    return if_err;
}

esp_err_t sx1262_cmd_set_tx(spi_device_handle_t radio, uint32_t timeout_ms) {
    // table 13-6 and 13-7
    // ticks = ms x 64
    // we send number of ticks over spi as the duration

    uint32_t timeout_ticks = timeout_ms * 64;
    uint8_t timeout_ticks_high = (timeout_ticks >> 16) & 0xFF;
    uint8_t timeout_ticks_mid = (timeout_ticks >> 8) & 0xFF;
    uint8_t timeout_ticks_low = timeout_ticks & 0xFF;

    uint8_t tx[4] = {SET_TX, timeout_ticks_high, timeout_ticks_mid, timeout_ticks_low};

    esp_err_t if_err = send_command(radio, "set tx", tx, sizeof(tx), NULL, 10000);
    return if_err;

}

// will return the value of the irq register
esp_err_t sx1262_cmd_get_irq_status(spi_device_handle_t radio, uint16_t* irq_status_out) {

    uint8_t tx[4] = {GET_IRQ_STATUS, NO_OP, NO_OP, NO_OP};
    uint8_t rx[4];

    esp_err_t if_err = send_command(radio, "get irq status", tx, sizeof(tx), rx, 10000);
    if (if_err != ESP_OK) return if_err;

    *irq_status_out = (rx[2] << 8) | rx[3];
    return if_err;
}

// from manual:
/* "This function clears an IRQ flag in the IRQ register by setting to 1 the bit of ClearIrqParam corresponding to the same
position as the IRQ flag to be cleared. As an example, if bit 0 of ClearIrqParam is set to 1 then IRQ flag at bit 0 of IRQ register
is cleared."*/
esp_err_t sx1262_cmd_clear_irq_status(spi_device_handle_t radio, uint16_t clear_irq_param) {

    uint8_t clear_irq_param_high = (clear_irq_param >> 8) & 0xFF;
    uint8_t clear_irq_param_low = (clear_irq_param) & 0xFF;

    uint8_t tx[3] = {CLEAR_IRQ_STATUS, clear_irq_param_high, clear_irq_param_low};

    esp_err_t if_err = send_command(radio, "clear irq status", tx, sizeof(tx), NULL, 10000);
    return if_err;
}

esp_err_t sx1262_cmd_set_rx(spi_device_handle_t radio, uint32_t timeout_ms) {

    uint32_t timeout_ticks = 0xFFFFFF; // set to continuous mode// todo: change later !timeout_ms * 64;
    uint8_t timeout_high = (timeout_ticks >> 16) & 0xFF;
    uint8_t timeout_mid = (timeout_ticks >> 8) & 0xFF;
    uint8_t timeout_low = timeout_ticks & 0xFF;

    uint8_t tx[4] = {SET_RX, timeout_high, timeout_mid, timeout_low};

    esp_err_t if_err = send_command(radio, "set rx", tx, sizeof(tx), NULL, 10000);
    return if_err;
}

// return length of the last received packet and the address of the first byte received
esp_err_t sx1262_cmd_get_rx_buffer_status(spi_device_handle_t radio, uint8_t* rx) {
    //13.5.2

    uint8_t tx[4] = {GET_RX_BUFFER_STATUS, NO_OP, NO_OP, NO_OP};
    uint8_t rx_temp[4];

    esp_err_t if_err = send_command(radio,"get rx buffer status", tx, sizeof(tx), rx_temp, 10000);

    if (if_err == ESP_OK) {
        memcpy(rx, &rx_temp[1], 3); // leave out byte 0 from the rx, begin at index 1  - table 13-78
    }

    return if_err;

}

esp_err_t sx1262_cmd_read_buffer(spi_device_handle_t radio, uint8_t start_offset, uint8_t *data, size_t rx_len) {
    // 13.2.4

    uint8_t tx[2 + rx_len]; // 2 + because opcode and offset
    tx[0] = READ_BUFFER;
    tx[1] = start_offset;
    // start at position 2 for this tx
    for (size_t i = 2; i < sizeof(tx); i++)
    {
        tx[i] = NO_OP;
    } // fill everything after opcode + address with NO_OP

    uint8_t rx_temp[rx_len];

    esp_err_t if_err = send_command(radio, "ReadBuffer", tx, sizeof(tx), rx_temp, 10000);

    // dest, source, len
    if (if_err == ESP_OK)
    {
        memcpy(data, &rx_temp[3], rx_len);
    } // data to host for this spi transaction starts at index 3

    return if_err;
}

esp_err_t sx1262_cmd_get_packet_status(spi_device_handle_t radio, uint8_t* rx) {
    uint8_t tx[5] = {GET_PACKET_STATUS, NO_OP, NO_OP, NO_OP, NO_OP};

    esp_err_t if_err = send_command(radio, "Get packet status", tx, sizeof(tx), rx, 10000);
    return if_err;

}

esp_err_t sx1262_cmd_get_rssi_inst(spi_device_handle_t radio,  int8_t* rssi_inst) {
    uint8_t tx[3] = {GET_RSSI_INST, NO_OP, NO_OP};
    uint8_t rx_temp[3];

    esp_err_t if_err = send_command(radio, "Get instant RSSI", tx, sizeof(tx), rx_temp, 10000);

     if (if_err == ESP_OK)
    {
        int8_t signal_power_dbm = -(rx_temp[2])/2;
        *rssi_inst = signal_power_dbm;
    } // data to host for this spi transaction starts at index 3
    return if_err;
}

double estimate_airtime_ms(uint8_t sf, uint8_t bw, uint8_t crc_activated, uint8_t explicit_header, uint8_t n_symbols) {
    // is this even necessary? 
    // it's a nice to have for setting the tx timeout depending on these settings
}
