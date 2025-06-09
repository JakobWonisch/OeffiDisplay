from machine import Pin, I2C
import sh1106
from writer import Writer
import helvetica
import network
import random
import gc
import asyncio
import os

try:
  import usocket as socket
except:
  import socket
  
value = "hello"
socketHandle = None
  
def web_page():
    return """<html><head> <title>ESP Web Server</title> <meta name="viewport" content="width=device-width, initial-scale=1">
  <link rel="icon" href="data:,"> <style>html{font-family: Helvetica; display:inline-block; margin: 0px auto; text-align: center;}
  h1{color: #0F3376; padding: 2vh;}p{font-size: 1.5rem;}.button{display: inline-block; background-color: #e7bd3b; border: none; 
  border-radius: 4px; color: white; padding: 16px 40px; text-decoration: none; font-size: 30px; margin: 2px; cursor: pointer;}
  .button2{background-color: #4286f4;}</style></head><body> <h1>ESP Web Server</h1> 
  <p>GPIO state: <strong>NONE</strong></p><p><a href="/?led=on"><button class="button">ON</button></a></p>
  <p><a href="/?led=off"><button class="button button2">OFF</button></a></p></body></html>"""

async def serve():
    global value, socketHandle
    
    f = open("test.html")
    page = f.read()
    
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setblocking(False)
    s.bind(('', 80))
    s.listen(5)
    socketHandle = s
    
    print("listening")

    try:
        while True:
          try:
              conn, addr = s.accept()
          except KeyboardInterrupt:
              break
          except:
              print("no connection")
              await asyncio.sleep(1)
              continue
            
          conn.setblocking(False)
          print('Got a connection from %s' % str(addr))
          
          try:
              request = conn.recv(1024)
              request = str(request)
          except:
              print("request error")
              conn.close()
              continue
          print('Content = %s' % request)
          
          m1 = "test="
          m2 = " HTTP"
          i1 = request.find(m1)
          i2 = request.find(m2)
          print("1: " + str(i1 + len(m1)) + " 2: " + str(i2))
          
          if i1 >= 0 and i1 < i2:
              # value = str(random.random())
              value = request[(i1 + len(m1)):i2]
#               value = request[13:17]
              print("value parsed: " + value)
         
          response = page
          conn.send('HTTP/1.1 200 OK\n')
          conn.send('Content-Type: text/html\n')
          conn.send('Connection: close\n\n')
          conn.sendall(response)
          conn.close()
    except KeyboardInterrupt:
        print("Closing socket")
        s.close()

def render(display):
    global value
    display.fill(0)
    
    wri = Writer(display, helvetica)
    Writer.set_textpos(display, 0, 0)  # verbose = False to suppress console output
    wri.printstring('Sunday\n')
    wri.printstring('12 Aug 2018\n')
    # wri.printstring('10.30am' + str(time.ticks_ms()))
    # wri.printstring('10.30am' + str(time.localtime()[5]))
    wri.printstring(value)
    display.show()
    
async def renderLoop(display):
    while(True):
        render(display)
        await asyncio.sleep(1)

async def main(display):
#     asyncio.create_task(serve())
#     await asyncio.sleep(10)
    global socketHandle
    
    try:
        await asyncio.gather(serve(), renderLoop(display))
    except KeyboardInterrupt:
        print("closing socket globally")
        if socketHandle is not None:
            socketHandle.close()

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
    
    print(ap.ifconfig())
    
    gc.collect()
    
    asyncio.run(main(display))

