"""Evaluate the subset of SharpSSAT's trace formats used by the cache fixture."""


def strategy(path, inputs, output):
    # Each .names gate has one cube. Outside the cube its output is inverted.
    wires = dict(inputs)
    lines = iter(path.read_text().splitlines())
    for line in lines:
        if line.startswith(".names "):
            _, *args, name = line.split()
            *pattern, bit = next(lines).split()
            actual = "".join(str(int(wires[arg])) for arg in args)
            wires[name] = (actual == "".join(pattern)) == (bit == "1")
    return wires[output]


def literal(bits, index):
    return bits[abs(index) - 1] == (index > 0)


def dnnf(path, bits):
    lines = iter(path.read_text().splitlines())
    header = next(lines).split()
    values = []
    for line in lines:
        kind, *fields = line.split()
        args = list(map(int, fields))
        if kind == "L":
            value = literal(bits, args[0])
        elif kind == "D":
            var, low, high = args
            value = values[high if bits[var - 1] else low]
        elif kind == "A":
            value = all(values[i] for i in args[1:])
        elif line == "O 0 0":
            value = False
        else:
            raise ValueError(line)
        values.append(value)
    assert len(values) == int(header[1])
    return values[-1]


def certificate(path, bits):
    # Nodes precede their outgoing edges. Each edge conjoins its literals
    # with the completed child. The first decision after the constants is root.
    values = {}
    conjunctions = set()
    for line in path.read_text().splitlines():
        first, second, *tail = line.split()
        if first in ("t", "f", "a", "o"):
            values[int(second)] = first in ("t", "a")
            if first == "a":
                conjunctions.add(int(second))
        else:
            parent = int(first)
            edge = values[int(second)] and all(literal(bits, int(i)) for i in tail[:-1])
            if parent in conjunctions:
                values[parent] &= edge
            else:
                values[parent] |= edge
    return values[3]
