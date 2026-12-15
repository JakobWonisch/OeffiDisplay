
# does not work on esp32
# from abc import ABC, abstractmethod
from machine import Pin, I2C
import external.sh1106 as sh1106
from external.writer import Writer
import external.helvetica as helvetica

from constants import (
    DEFAULT_DISPLAY_MODE,
    DISPLAY_CHARACTERS,
    DISPLAY_MODE_ONE_LINE,
    REALTIME_MESSAGE_LINE_ID,
    REALTIME_NUMBER_DEPARTURES,
)
from external.umlaut import remove_umlaut


class Renderer:
    
    def __init__(self):
        self.departures = []
        self.lines = []
        self.page = 0
        self.departureNumber = -1
        self.displayMode = DEFAULT_DISPLAY_MODE
        
    def updateDepartures(self, departures, displayMode=DEFAULT_DISPLAY_MODE):
        if displayMode != self.displayMode:
            self.displayMode = displayMode
            self.page = 0
            self.departureNumber = -1

        self.departures = departures
        self.lines = sorted(list(set([f"{x.line}|{x.trip}" for x in self.departures])))

        if len(self.lines) == 0:
            self.page = 0
            self.departureNumber = -1
            self.render()
            return
        
        if self.displayMode == DISPLAY_MODE_ONE_LINE:
            if self.departureNumber < 0:
                self.departureNumber = 0
                self.page = 0
            else:
                self.page += 1
                if self.page >= len(self.lines):
                    self.page = 0
        else:
            self.departureNumber += 1
            
            if self.departureNumber >= REALTIME_NUMBER_DEPARTURES:
                self.departureNumber = 0
                self.page += 1
                
                if self.page >= (len(self.lines) / 2):
                    self.page = 0

            # the number of lines can shrink between updates
            if self.page * 2 >= len(self.lines):
                self.page = 0
                
        self.render()
        
    def render(self):
        self.clear()

        if self.displayMode == DISPLAY_MODE_ONE_LINE:
            if len(self.lines) <= self.page:
                self.drawLine(0, [
                    "No departures",
                    "available",
                    ])
                self.show()
                return

            self.renderAllDeparturesForLine(self.lines[self.page])
            return
        
        if len(self.lines) <= self.page * 2:
            self.clear()
            self.drawLine(0, [
                "No departures",
                "available",
                ])
            self.show()
            return
        
        self.renderDepartureForLine(self.lines[self.page * 2], 0)
        
        if len(self.lines) > self.page * 2 + 1:
            self.renderDepartureForLine(self.lines[self.page * 2 + 1], 1)

    def renderAllDeparturesForLine(self, lineAndTrip):
        if lineAndTrip == REALTIME_MESSAGE_LINE_ID:
            messages = sorted(list(filter(lambda x: x.line == REALTIME_MESSAGE_LINE_ID, self.departures)), key=lambda x: x.countdown)
            self.drawLine(0, messages[0])
            if len(messages) > 1:
                self.drawLine(1, messages[1])
            self.show()
            return

        parts = lineAndTrip.split("|")
        line = parts[0]
        trip = parts[1]

        departures = sorted(list(filter(lambda x: x.line == line and x.trip == trip, self.departures)), key=lambda x: x.countdown)

        self.drawLine(0, self.departureToText(departures[0]))
        if len(departures) > 1:
            self.drawLine(1, self.departureToText(departures[1]))

        self.show()
    
    def renderError(self, texts):
        self.clear()
        self.drawLine(0, texts)
        self.show()
    
    def renderDepartureForLine(self, lineAndTrip, textLine):
        if lineAndTrip == REALTIME_MESSAGE_LINE_ID:
            messages = sorted(list(filter(lambda x: x.line == REALTIME_MESSAGE_LINE_ID, self.departures)), key=lambda x: x.countdown)
            self.drawLine(textLine, messages[self.departureNumber % len(messages)])
            
        parts = lineAndTrip.split("|")
        
        line = parts[0]
        trip = parts[1]
        
        departures = sorted(list(filter(lambda x: x.line == line and x.trip == trip, self.departures)), key=lambda x: x.countdown)
        
        self.drawLine(textLine, self.departureToText(departures[self.departureNumber % len(departures)]))
        
        self.show()
    
    def departureToText(self, departure):
        if departure.line == REALTIME_MESSAGE_LINE_ID:
            return departure.direction[:DISPLAY_CHARACTERS]

        countdown = departure.countdown if departure.countdown > 0 else "*"
        direction = remove_umlaut(departure.direction)
            
        return [
            f"{departure.line:<{DISPLAY_CHARACTERS-len(str(countdown))}}{str(countdown)}",
            f"{direction[:DISPLAY_CHARACTERS]:<{DISPLAY_CHARACTERS}}"
        ]
    
    def drawLine(self, textLine, texts):
        raise NotImplementedError("not implemented")
    
    def clear(self, textLine, text):
        pass
    
    def show(self, textLine, text):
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
        self.display.flip(True)

        self.display.sleep(False)
        self.display.fill(0)
        # display.text('Testing 1', 0, 0, 1)
        # display.show()

        # self.writer = Writer(self.display, helvetica)
        # Writer.set_textpos(self.display, 0, 0)  # verbose = False to suppress console output
        
        self.display.text('Oeffi Display', 0, 0)
        # self.writer.printstring('Öffi Display')
        
        self.display.show()

    def drawLine(self, line, texts):
        lineHeight = 16
        yOffset = 3
        print("line " + str(line) + ": " + "/".join(texts))
        self.display.text(texts[0], 0, (line * 2) * lineHeight + yOffset)
        
        if len(texts) > 1:
            self.display.text(texts[1], 0, (line * 2 + 1) * lineHeight + yOffset)
        
        # Writer.set_textpos(self.display, 0, (line * 2) * lineHeight)
        # self.writer.printstring(texts[0])
        # Writer.set_textpos(self.display, 0, (line * 2 + 1) * lineHeight)
        # self.writer.printstring(texts[1])
        
        
    def clear(self):
        self.display.fill(0)
        
    def show(self):
        self.display.show()


# global reference
# renderer = DebugRenderer()
renderer = DisplayRenderer()

def getRenderer():
    global renderer
    
    return renderer
