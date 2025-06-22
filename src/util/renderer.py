
# does not work on esp32
# from abc import ABC, abstractmethod
from machine import Pin, I2C
import external.sh1106 as sh1106
from external.writer import Writer
import external.helvetica as helvetica

from constants import DISPLAY_CHARACTERS, REALTIME_MESSAGE_LINE_ID, REALTIME_NUMBER_DEPARTURES


class Renderer:
    
    def __init__(self):
        self.departures = []
        self.lines = []
        self.page = 0
        self.departureNumber = -1
        
    def updateDepartures(self, departures):
        self.departures = departures
        self.lines = sorted(list(set([f"{x.line}|{x.trip}" for x in self.departures])))
        
        # print("d:")
        # print(self.departureNumber)
        # print(self.page)
        self.departureNumber += 1
        
        if self.departureNumber >= REALTIME_NUMBER_DEPARTURES:
            self.departureNumber = 0
            self.page += 1
            
            if self.page >= (len(self.lines) / 2):
                self.page = 0
                
        # print("---")
        # print(self.departureNumber)
        # print(self.page)
        self.render()
        
    def render(self):
        self.clear()
        
        if len(self.lines) <= self.page * 2:
            return
        
        self.renderDepartureForLine(self.lines[self.page * 2], 0)
        
        if len(self.lines) > self.page * 2 + 1:
            self.renderDepartureForLine(self.lines[self.page * 2 + 1], 1)
    
    def renderDepartureForLine(self, lineAndTrip, textLine):
        if lineAndTrip == REALTIME_MESSAGE_LINE_ID:
            messages = sorted(list(filter(lambda x: x.line == REALTIME_MESSAGE_LINE_ID, self.departures)), key=lambda x: x.countdown)
            self.drawLine(textLine, messages[self.departureNumber % len(messages)])
            
        parts = lineAndTrip.split("|")
        
        line = parts[0]
        trip = parts[1]
        
        departures = sorted(list(filter(lambda x: x.line == line and x.trip == trip, self.departures)), key=lambda x: x.countdown)
        
        self.drawLine(textLine, self.departureToText(departures[self.departureNumber % len(departures)]))
    
    def departureToText(self, departure):
        if departure.line == REALTIME_MESSAGE_LINE_ID:
            return departure.direction[:DISPLAY_CHARACTERS]

        countdown = departure.countdown if departure.countdown > 0 else "*"
        # three chars + space for line     -      two chars + space for countdown
        lineAndTimeCharCount = 4 + 3
        directionChars = DISPLAY_CHARACTERS - lineAndTimeCharCount
        
        if directionChars < 0:
            directionChars = 0
            
        return [
            f"{departure.line:<{DISPLAY_CHARACTERS-len(str(countdown))}}{str(countdown)}",
            f"{departure.direction[:DISPLAY_CHARACTERS]:<{DISPLAY_CHARACTERS}}"
        ]
    
    def drawLine(self, textLine, texts):
        raise NotImplementedError("not implemented")
    
    def clear(self, textLine, text):
        pass
    
    
class DebugRenderer(Renderer):
    def drawLine(self, line, texts):
        print("line " + str(line) + ": " + "/".join(texts))
    
class DisplayRenderer(Renderer):
    def __init__(self):
        super(DisplayRenderer, self).__init__()
        i2c = I2C(scl=Pin(22), sda=Pin(21), freq=400000)
        self.display = sh1106.SH1106_I2C(128, 64, i2c, None)

        self.display.contrast(255)
        self.display.invert(False)

        self.display.sleep(False)
        self.display.fill(0)
        # display.text('Testing 1', 0, 0, 1)
        # display.show()

        wri = Writer(self.display, helvetica)
        Writer.set_textpos(self.display, 0, 0)  # verbose = False to suppress console output
        # wri.printstring('Sunday\n')
        # wri.printstring('12 Aug 2018\n')
        # wri.printstring('10.30am' + str(time.ticks_ms()))
        # wri.printstring('10.30am' + str(time.localtime()[5]))
        
        self.display.text('Öffi Display', 0, 0)
        
        self.display.show()

    def drawLine(self, line, texts):
        lineHeight = 16
        # TODO: render to display
        print("line " + str(line) + ": " + "/".join(texts))
        self.display.text(texts[0], 0, (line * 2) * lineHeight)
        self.display.text(texts[1], 0, (line * 2 + 1) * lineHeight)
        self.display.show()
        
    def clear(self):
        self.display.fill(0)

