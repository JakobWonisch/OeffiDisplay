import asyncio
from constants import DISPLAY_CHARACTERS
from util.renderer import getRenderer
from util.admin_server import serve
from util.realtime import updateData
import time

async def main():
    await asyncio.gather(serve(), updateData())

def run():
    try:
        asyncio.run(main())
    except Exception as e:
        errorString = "Error occurred: " + str(e)
        print(errorString)
        
        lines = []
        
        i = 0
        l = DISPLAY_CHARACTERS
        while len(lines) < 4 and i * l < len(errorString):
            lines.append(errorString[(i*l):((i+1) * l)])
            i += 1
        
        renderer = getRenderer()
        
        renderer.clear()
        renderer.drawLine(0, lines[0:2])
        renderer.drawLine(1, lines[2:4])
        renderer.show()
        time.sleep(1)
