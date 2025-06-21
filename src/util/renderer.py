
# does not work on esp32
# from abc import ABC, abstractmethod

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
            
        # return f"{departure.line.ljust(3, " ")} {departure.direction[:directionChars].ljust(directionChars, " ")} {str(countdown).rjust(2, " ")}"
        return f"{departure.line:<3} {departure.direction[:directionChars]:<{directionChars}} {str(countdown):>2}"
    
    def drawLine(self, textLine, text):
        raise NotImplementedError("not implemented")
    
    
class DebugRenderer(Renderer):
    def drawLine(self, line, text):
        print("line " + str(line) + ": " + text)
    
class DisplayRenderer(Renderer):
    def drawLine(self, line, text):
        # TODO: render to display
        pass
