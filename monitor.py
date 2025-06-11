from util.realtime import *
from util.stops import *

s = get_stops()

for a in s:
    print("s: " + str(a.id) + " " + a.name)


test = [ 1534, 4411 ]
r = get_realtime(test)

for d in r:
    print(d)