import asyncio
from util.renderer import DisplayRenderer
from util.admin_server import serve
from util.realtime import updateData

async def main():
    # renderer = DebugRenderer()
    renderer = DisplayRenderer()
    
    await asyncio.gather(serve(renderer), updateData(renderer))
        
def run():
    asyncio.run(main())