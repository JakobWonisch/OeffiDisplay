from machine import Pin, I2C
import sh1106
from writer import Writer
import helvetica
import network
import random


def run():
    i2c = I2C(scl=Pin(22), sda=Pin(21), freq=400000)
    display = sh1106.SH1106_I2C(128, 64, i2c, None)


    display.contrast(255)
    display.invert(False)

    display.sleep(False)
    display.fill(0)
    # display.text('Testing 1', 0, 0, 1)
    # display.show()

    wri = Writer(display, helvetica)
    Writer.set_textpos(display, 0, 0)  # verbose = False to suppress console output
    wri.printstring('Sunday\n')
    wri.printstring('12 Aug 2018\n')
    # wri.printstring('10.30am' + str(time.ticks_ms()))
    # wri.printstring('10.30am' + str(time.localtime()[5]))
    wri.printstring('10.30am' + str(random.random()))
    display.show()

    ap = network.WLAN(network.WLAN.IF_AP) # create access-point interface
    ap.config(ssid='ESP-AP1', key='password', security=3)              # set the SSID of the access point
    ap.config(max_clients=10)             # set how many clients can connect to the network
    ap.active(True)                       # activate the interface

