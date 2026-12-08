"""A strict stand-in MQTT broker for the tests: user "user", password "right". Prints the port it listens on."""
import socket
import struct

server = socket.create_server(('127.0.0.1', 0))
print(server.getsockname()[1], flush=True)


def exact(c, n):
    data = b''
    while len(data) < n:
        part = c.recv(n - len(data))
        if not part:
            raise EOFError
        data += part
    return data


def packet(c):
    kind = exact(c, 1)[0]
    length, shift = 0, 0
    while True:
        b = exact(c, 1)[0]
        length |= (b & 0x7F) << shift
        shift += 7
        if not b & 0x80:
            return kind, exact(c, length)


def string(body, at):
    n = struct.unpack_from('>H', body, at)[0]
    return body[at + 2:at + 2 + n], at + 2 + n


while True:
    c, _ = server.accept()
    try:
        kind, body = packet(c)
        name, at = string(body, 0)
        assert kind == 0x10 and name == b'MQTT' and body[at] == 4
        flags = body[at + 1]
        _, at = string(body, at + 4)
        password = b''
        if flags & 0x80:
            _, at = string(body, at)
            password, at = string(body, at)
        assert at == len(body)
        code = 0 if password == b'right' else 5
        c.sendall(bytes([0x20, 2, 0, code]))
        while code == 0:
            kind, body = packet(c)
            if kind == 0xE0:
                break
            assert kind & 0xF6 == 0x32, 'expected a QoS 1 publish'
            topic, at = string(body, 0)
            c.sendall(bytes([0x40, 2]) + body[at:at + 2])
    except EOFError:
        pass
    finally:
        c.close()
