"""Reader for Gothic II compiled scripts (GOTHIC.DAT, Daedalus bytecode): symbols, constant locations, code."""
import struct

OP_MOVI, OP_MULMOVI, OP_NOP, OP_RET = 9, 21, 45, 60
OP_CALL, OP_CALLEXT, OP_PUSHI, OP_PUSHV, OP_PUSHVI, OP_JMP, OP_JZ, OP_SETINST = 61, 62, 64, 65, 67, 75, 76, 80
OP_PUSHVV = 245
ARG4 = {OP_CALL, OP_CALLEXT, OP_PUSHI, OP_PUSHV, OP_PUSHVI, OP_JMP, OP_JZ, OP_SETINST}
T_FLOAT, T_INT, T_STRING, T_CLASS, T_FUNC, T_PROTO, T_INST = 1, 2, 3, 4, 5, 6, 7
F_CONST, F_CLASSVAR, F_EXTERNAL = 1, 4, 8


class Dat:
    """Parsed GOTHIC.DAT: symbol names/types/addresses, file offsets of int values, and the bytecode."""

    def __init__(self, data):
        self.data = bytes(data)
        d = self.data
        p = 1
        n = struct.unpack_from("<I", d, p)[0]
        p += 4 + 4 * n
        self.names, self.types, self.counts, self.flags, self.addr = [], [], [], [], []
        self.int_off = {}   # symbol index -> file offset of its first int value
        for i in range(n):
            named = struct.unpack_from("<I", d, p)[0]
            p += 4
            name = ""
            if named:
                e = d.index(b"\n", p)
                name = d[p:e].decode("latin1")
                p = e + 1
            _, bits = struct.unpack_from("<II", d, p)
            p += 8 + 20
            count, typ, flags = bits & 0xFFF, (bits >> 12) & 0xF, (bits >> 16) & 0x3F
            a = None
            if not flags & F_CLASSVAR:
                if typ in (T_FLOAT, T_INT):
                    if typ == T_INT and count:
                        self.int_off[i] = p
                    p += 4 * count
                elif typ == T_STRING:
                    for _ in range(count):
                        p = d.index(b"\n", p) + 1
                elif typ == T_CLASS:
                    p += 4
                elif typ in (T_FUNC, T_PROTO, T_INST):
                    a = struct.unpack_from("<I", d, p)[0]
                    p += 4
            p += 4  # parent
            self.names.append(name)
            self.types.append(typ)
            self.counts.append(count)
            self.flags.append(flags)
            self.addr.append(a if not flags & F_EXTERNAL else None)
        self.size_off = p
        self.stack_size = struct.unpack_from("<I", d, p)[0]
        self.code_off = p + 4
        if self.code_off + self.stack_size != len(d):
            raise ValueError("bytecode does not end at the end of the file")
        self.index = {nm: i for i, nm in enumerate(self.names)}

    @property
    def code(self):
        return self.data[self.code_off:]

    def func(self, name):
        i = self.index[name]
        return i, self.addr[i]

    def int_value(self, name):
        return struct.unpack_from("<i", self.data, self.int_off[self.index[name]])[0]

    def instructions(self, addr):
        """(address, op, arg, array index) from addr up to and including the first RET."""
        code, pc = self.code, addr
        while True:
            op = code[pc]
            if op in ARG4:
                yield pc, op, struct.unpack_from("<i", code, pc + 1)[0], None
                pc += 5
            elif op == OP_PUSHVV:
                yield pc, op, struct.unpack_from("<i", code, pc + 1)[0], code[pc + 5]
                pc += 6
            else:
                yield pc, op, None, None
                pc += 1
                if op == OP_RET:
                    return


