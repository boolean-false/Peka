local value=sensor()
assert(value>=0 and value<=100)
local power=100-value
assert(motor(power))
print(string.format("D2  %d -> %d",value,power))
