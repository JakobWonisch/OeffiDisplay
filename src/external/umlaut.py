def remove_umlaut(string):
    """
    Removes umlauts from strings and replaces them with the letter+e convention
    :param string: string to remove umlauts from
    :return: unumlauted string
    """
    u = 'ü'.encode()
    U = 'Ü'.encode()
    a = 'ä'.encode()
    A = 'Ä'.encode()
    o = 'ö'.encode()
    O = 'Ö'.encode()
    ss = 'ß'.encode()

    string = string.encode()
    string = string.replace(u, b'ue')
    string = string.replace(U, b'UE')
    string = string.replace(a, b'ae')
    string = string.replace(A, b'AE')
    string = string.replace(o, b'oe')
    string = string.replace(O, b'OE')
    string = string.replace(ss, b'ss')

    string = string.decode('utf-8')
    return string