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

# Nomes para o preview e o log. Poses 0-2 vêm de Mimica::pose(); 3-5 = standby (dormindo/acordando/deitando).
POSES = ["em_pe", "pata_esq_no_ar", "pata_dir_no_ar", "dormindo", "acordando", "deitando"]
# Ordem de motor::Motion em firmware/src/motor/spider.h
MOTIONS = ["M_NONE", "M_STAND", "M_FORWARD", "M_BACKWARD", "M_ROTATE_L", "M_ROTATE_R", "M_TILT_F", "M_TILT_B",
           "M_TILT_L", "M_TILT_R", "M_TILT_N", "M_CROUCH", "M_LUNGE", "M_SLEEP_POSE", "M_ZERO", "M_LIE",
           "M_RAISE_RF", "M_RAISE_LF", "M_WAVE", "M_LOWER_LF", "M_WAVE_LF", "M_LOWER_RF", "M_LIE_DOWN", "M_DANCE"]
STATUS_VALIDADE = 1.5   # s; AJS1 mais velho que isso não é mostrado (a DE0 manda a cada ~0,1 s)


def status_texto(status, idade):
    """(seq, pose, motion, linked) + idade em s -> "<pose> <motion>", ou "--" se não há status recente."""
    if status is None or idade is None or idade > STATUS_VALIDADE:
        return "--"
    _, pose, motion, _ = status
    pn = POSES[pose] if pose < len(POSES) else "?%d" % pose
    mn = MOTIONS[motion] if motion < len(MOTIONS) else "?%d" % motion
    return "%s %s" % (pn, mn)
