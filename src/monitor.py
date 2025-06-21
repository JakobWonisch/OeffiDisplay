import asyncio
from util.admin_server import serve
from util.realtime import updateData

async def main():
    await asyncio.gather(serve(), updateData())
        
asyncio.run(main())