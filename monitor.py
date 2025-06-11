from util.realtime import *
from util.stops import *

s = get_stops()

for a in s:
    print("s: " + str(a.id) + " " + a.name)