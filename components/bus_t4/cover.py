"""Expose a Nice Bus T4 controller as an ESPHome cover."""

from esphome import pins
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import cover, uart
from esphome.const import CONF_ADDRESS, CONF_ID, CONF_USE_ADDRESS

DEPENDENCIES = ["uart"]

CONF_RX_LED = "rx_led"
CONF_TX_LED = "tx_led"

bus_t4_ns = cg.esphome_ns.namespace("bus_t4")
NiceBusT4 = bus_t4_ns.class_("NiceBusT4", cover.Cover, cg.Component, uart.UARTDevice)

CONFIG_SCHEMA = (
    cover.cover_schema(NiceBusT4)
    .extend(
        {
            cv.Optional(CONF_ADDRESS): cv.hex_uint16_t,
            cv.Optional(CONF_USE_ADDRESS): cv.hex_uint16_t,
            cv.Optional(CONF_RX_LED): pins.gpio_output_pin_schema,
            cv.Optional(CONF_TX_LED): pins.gpio_output_pin_schema,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA)
)

FINAL_VALIDATE_SCHEMA = uart.final_validate_device_schema(
    "bus_t4",
    baud_rate=19200,
    require_tx=True,
    require_rx=True,
    data_bits=8,
    parity="NONE",
    stop_bits=1,
)


async def to_code(config):
    uart.request_tx_break()
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await cover.register_cover(var, config)
    await uart.register_uart_device(var, config)

    if CONF_ADDRESS in config:
        cg.add(var.set_to_address(config[CONF_ADDRESS]))
    if CONF_USE_ADDRESS in config:
        cg.add(var.set_from_address(config[CONF_USE_ADDRESS]))
    if CONF_RX_LED in config:
        cg.add(var.set_rx_led(await cg.gpio_pin_expression(config[CONF_RX_LED])))
    if CONF_TX_LED in config:
        cg.add(var.set_tx_led(await cg.gpio_pin_expression(config[CONF_TX_LED])))
