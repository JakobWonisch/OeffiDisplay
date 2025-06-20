

from abc import ABC, abstractmethod

from constants import REALTIME_MESSAGE_LINE_ID, REALTIME_NUMBER_DEPARTURES


class Renderer(ABC):
    
    def __init__(self):
        self.departures = []
        self.lines = []
        self.page = 0
        self.departureNumber = 0
        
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
        return f"{departure.line} {departure.direction} {departure.countdown}"
    
    @abstractmethod
    def drawLine(self, textLine, text):
        raise NotImplementedError("not implemented")
    
    
class DebugRenderer(Renderer):
    def drawLine(self, line, text):
        print("line " + str(line) + ": " + text)
    
class DisplayRenderer(Renderer):
    def drawLine(self, line, text):
        # TODO: render to display
        pass