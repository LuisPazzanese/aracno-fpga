"""Protocolo AJG1 (gesto, Pi -> DE0, UDP 5600) e AJS1 (status, DE0 -> Pi, UDP 5601). Little-endian."""
import struct

MAGIC_GESTO = b"AJG1"
MAGIC_STATUS = b"AJS1"
TAMANHO = 12
_FMT = "<IBBBB"


def pack_gesture(seq, gesture, conf, flags):
    """AJG1: magic + seq u32 + gesture u8 + conf u8 + flags u8 + reservado u8 (=0). 12 bytes.

    flags bit0 = pessoa vista.
    """
    return MAGIC_GESTO + struct.pack(_FMT, seq & 0xFFFFFFFF, gesture, conf, flags, 0)


def unpack_status(b):
    """AJS1 -> (seq, pose, motion, linked). ValueError se o tamanho ou o magic não batem."""
    if len(b) != TAMANHO or bytes(b[:4]) != MAGIC_STATUS:
        raise ValueError("pacote AJS1 inválido")
    seq, pose, motion, linked, _ = struct.unpack(_FMT, bytes(b[4:]))
    return seq, pose, motion, linked
