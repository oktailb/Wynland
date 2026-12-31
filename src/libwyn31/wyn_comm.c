#define _GNU_SOURCE

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include "windows.h"

#define WYN_MAX_COMM 8

typedef struct WynCommPort {
    int  in_use;
    int  fd;
    char dev[128];
    UINT err;
    UINT evt_mask;
    DCB  dcb;
} WynCommPort;

static WynCommPort g_ports[WYN_MAX_COMM];

static int resolve_comm_device(LPCSTR name, char *out, size_t out_sz) {
    if (!name || !name[0]) return 0;
    char tmp[128];
    snprintf(tmp, sizeof(tmp), "%s", name);
    size_t len = strlen(tmp);
    while (len > 0 && (tmp[len - 1] == ':' || tmp[len - 1] == ' ')) {
        tmp[--len] = '\0';
    }
    if (len == 0) return 0;
    if (strncasecmp(tmp, "COM", 3) == 0 && len == 4 && tmp[3] >= '1' && tmp[3] <= '4') {
        int idx = tmp[3] - '1';
        snprintf(out, out_sz, "/dev/ttyS%d", idx);
        return 1;
    }
    if (strncmp(tmp, "/dev/", 5) == 0) {
        snprintf(out, out_sz, "%s", tmp);
        return 1;
    }
    return 0;
}

static speed_t baud_to_speed(UINT baud) {
    switch (baud) {
        case 50:     return B50;
        case 75:     return B75;
        case 110:    return B110;
        case 134:    return B134;
        case 150:    return B150;
        case 300:    return B300;
        case 600:    return B600;
        case 1200:   return B1200;
        case 1800:   return B1800;
        case 2400:   return B2400;
        case 4800:   return B4800;
        case 9600:   return B9600;
        case 19200:  return B19200;
        case 38400:  return B38400;
        case 57600:  return B57600;
        case 115200: return B115200;
        default:     return B9600;
    }
}

static UINT speed_to_baud(speed_t sp) {
    switch (sp) {
        case B50:     return 50;
        case B75:     return 75;
        case B110:    return 110;
        case B134:    return 134;
        case B150:    return 150;
        case B300:    return 300;
        case B600:    return 600;
        case B1200:   return 1200;
        case B1800:   return 1800;
        case B2400:   return 2400;
        case B4800:   return 4800;
        case B9600:   return 9600;
        case B19200:  return 19200;
        case B38400:  return 38400;
        case B57600:  return 57600;
        case B115200: return 115200;
        default:      return 9600;
    }
}

static void termios_to_dcb(int cid, const struct termios *tio, DCB *dcb) {
    memset(dcb, 0, sizeof(*dcb));
    dcb->Id = (BYTE)cid;
    dcb->BaudRate = speed_to_baud(cfgetospeed(tio));
    switch (tio->c_cflag & CSIZE) {
        case CS5: dcb->ByteSize = 5; break;
        case CS6: dcb->ByteSize = 6; break;
        case CS7: dcb->ByteSize = 7; break;
        default:  dcb->ByteSize = 8; break;
    }
    if (tio->c_cflag & PARENB) {
        dcb->fParity = 1;
        dcb->Parity = (tio->c_cflag & PARODD) ? ODDPARITY : EVENPARITY;
    } else {
        dcb->Parity = NOPARITY;
    }
    dcb->StopBits = (tio->c_cflag & CSTOPB) ? TWOSTOPBITS : ONESTOPBIT;
    dcb->fBinary = 1;
    dcb->fOutX = (tio->c_iflag & IXON) ? 1 : 0;
    dcb->fInX = (tio->c_iflag & IXOFF) ? 1 : 0;
#ifdef CRTSCTS
    dcb->fOutxCtsFlow = (tio->c_cflag & CRTSCTS) ? 1 : 0;
#endif
}

static WynCommPort *get_port(int cid) {
    if (cid < 0 || cid >= WYN_MAX_COMM || !g_ports[cid].in_use) return NULL;
    return &g_ports[cid];
}

int OpenComm(LPCSTR lpszDevControl, UINT cbInQueue, UINT cbOutQueue) {
    (void)cbInQueue; (void)cbOutQueue;
    char dev[128];
    if (!resolve_comm_device(lpszDevControl, dev, sizeof(dev))) return IE_BADID;
    int slot = -1;
    for (int i = 0; i < WYN_MAX_COMM; ++i) {
        if (g_ports[i].in_use && strcmp(g_ports[i].dev, dev) == 0) return IE_OPEN;
        if (slot < 0 && !g_ports[i].in_use) slot = i;
    }
    if (slot < 0) return IE_MEMORY;
    int fd = open(dev, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        return (errno == ENOENT || errno == ENXIO || errno == ENODEV) ? IE_BADID : IE_HARDWARE;
    }
    struct termios tio;
    memset(&g_ports[slot], 0, sizeof(g_ports[slot]));
    g_ports[slot].in_use = 1;
    g_ports[slot].fd = fd;
    snprintf(g_ports[slot].dev, sizeof(g_ports[slot].dev), "%s", dev);
    if (tcgetattr(fd, &tio) == 0) {
        termios_to_dcb(slot, &tio, &g_ports[slot].dcb);
    } else {
        g_ports[slot].dcb.Id = (BYTE)slot;
        g_ports[slot].dcb.BaudRate = 9600;
        g_ports[slot].dcb.ByteSize = 8;
    }
    return slot;
}

int CloseComm(int idComDev) {
    WynCommPort *p = get_port(idComDev);
    if (!p) return IE_BADID;
    close(p->fd);
    memset(p, 0, sizeof(*p));
    return 0;
}

int ReadComm(int idComDev, void *lpvBuf, int cbRead) {
    WynCommPort *p = get_port(idComDev);
    if (!p || !lpvBuf || cbRead <= 0) return 0;
    ssize_t n = read(p->fd, lpvBuf, (size_t)cbRead);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
        p->err |= CE_IOE;
        return 0;
    }
    return (int)n;
}

int WriteComm(int idComDev, const void *lpvBuf, int cbWrite) {
    WynCommPort *p = get_port(idComDev);
    if (!p || !lpvBuf || cbWrite <= 0) return 0;
    ssize_t n = write(p->fd, lpvBuf, (size_t)cbWrite);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
        p->err |= CE_IOE;
        return 0;
    }
    return (int)n;
}

int FlushComm(int idComDev, int fnQueue) {
    WynCommPort *p = get_port(idComDev);
    if (!p) return IE_BADID;
    int q = (fnQueue == 0) ? TCOFLUSH : TCIFLUSH;
    return (tcflush(p->fd, q) == 0) ? 0 : IE_HARDWARE;
}

int GetCommState(int idComDev, DCB *lpdcb) {
    WynCommPort *p = get_port(idComDev);
    if (!p || !lpdcb) return IE_BADID;
    struct termios tio;
    if (tcgetattr(p->fd, &tio) == 0) {
        termios_to_dcb(idComDev, &tio, &p->dcb);
    }
    *lpdcb = p->dcb;
    return 0;
}

int SetCommState(const DCB *lpdcb) {
    if (!lpdcb) return IE_BADID;
    WynCommPort *p = get_port((int)lpdcb->Id);
    if (!p) return IE_BADID;
    struct termios tio;
    if (tcgetattr(p->fd, &tio) != 0) return IE_HARDWARE;
    cfmakeraw(&tio);
    tio.c_cflag |= (CLOCAL | CREAD);
    tio.c_cflag &= ~CSIZE;
    switch (lpdcb->ByteSize) {
        case 5:  tio.c_cflag |= CS5; break;
        case 6:  tio.c_cflag |= CS6; break;
        case 7:  tio.c_cflag |= CS7; break;
        default: tio.c_cflag |= CS8; break;
    }
    if (lpdcb->Parity == ODDPARITY) {
        tio.c_cflag |= (PARENB | PARODD);
    } else if (lpdcb->Parity == EVENPARITY) {
        tio.c_cflag |= PARENB;
        tio.c_cflag &= ~PARODD;
    } else {
        tio.c_cflag &= ~(PARENB | PARODD);
    }
    if (lpdcb->StopBits == TWOSTOPBITS) tio.c_cflag |= CSTOPB;
    else tio.c_cflag &= ~CSTOPB;

    if (lpdcb->fOutX) tio.c_iflag |= IXON;
    else tio.c_iflag &= ~IXON;
    if (lpdcb->fInX) tio.c_iflag |= IXOFF;
    else tio.c_iflag &= ~IXOFF;
#ifdef CRTSCTS
    if (lpdcb->fOutxCtsFlow) tio.c_cflag |= CRTSCTS;
    else tio.c_cflag &= ~CRTSCTS;
#endif
    speed_t sp = baud_to_speed(lpdcb->BaudRate);
    cfsetspeed(&tio, sp);
    if (tcsetattr(p->fd, TCSANOW, &tio) != 0) {
        p->err |= CE_MODE;
        return IE_HARDWARE;
    }
    p->dcb = *lpdcb;
    return 0;
}

int GetCommError(int idComDev, COMSTAT *lpStat) {
    WynCommPort *p = get_port(idComDev);
    if (!p) {
        if (lpStat) memset(lpStat, 0, sizeof(*lpStat));
        return CE_MODE;
    }
    if (lpStat) {
        memset(lpStat, 0, sizeof(*lpStat));
        int avail = 0;
        if (ioctl(p->fd, FIONREAD, &avail) == 0 && avail > 0) {
            lpStat->cbInQue = (UINT)avail;
        }
    }
    UINT err = p->err;
    p->err = 0;
    return (int)err;
}

int SetCommBreak(int idComDev) {
    WynCommPort *p = get_port(idComDev);
    if (!p) return IE_BADID;
    return (ioctl(p->fd, TIOCSBRK, 0) == 0) ? 0 : IE_HARDWARE;
}

int ClearCommBreak(int idComDev) {
    WynCommPort *p = get_port(idComDev);
    if (!p) return IE_BADID;
    return (ioctl(p->fd, TIOCCBRK, 0) == 0) ? 0 : IE_HARDWARE;
}

UINT *SetCommEventMask(int idComDev, UINT fuEvtMask) {
    WynCommPort *p = get_port(idComDev);
    static UINT dummy = 0;
    if (!p) return &dummy;
    p->evt_mask = fuEvtMask;
    return &p->evt_mask;
}

LONG EscapeCommFunction(int idComDev, int nFunction) {
    WynCommPort *p = get_port(idComDev);
    if (!p) return IE_BADID;
    int status = 0;
    switch (nFunction) {
        case SETDTR:
        case CLRDTR:
        case SETRTS:
        case CLRRTS:
            if (ioctl(p->fd, TIOCMGET, &status) != 0) return IE_HARDWARE;
            if (nFunction == SETDTR) status |= TIOCM_DTR;
            else if (nFunction == CLRDTR) status &= ~TIOCM_DTR;
            else if (nFunction == SETRTS) status |= TIOCM_RTS;
            else if (nFunction == CLRRTS) status &= ~TIOCM_RTS;
            return (ioctl(p->fd, TIOCMSET, &status) == 0) ? 0 : IE_HARDWARE;
        case SETXOFF:
            return (tcflow(p->fd, TCIOFF) == 0) ? 0 : IE_HARDWARE;
        case SETXON:
            return (tcflow(p->fd, TCION) == 0) ? 0 : IE_HARDWARE;
        default:
            return 0;
    }
}
