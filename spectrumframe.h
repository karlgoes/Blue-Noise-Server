#pragma once
#include <QByteArray>

// One notification: 0xfe, frame ID, little-endian first bin, attenuations.
struct SpectrumFrame {
    static constexpr int bins = 1574;
    static constexpr double step = 32000000.0 / 12 / 64 / 4096;
    static double hz(int bin) { return bin==bins-1 ? 16000.0 : bin*step; }
    QByteArray partial;
    char id = 0;
    QByteArray add(const QByteArray &packet) {
        if (packet.size()<5 || quint8(packet[0])!=0xfe) return {};
        int offset=quint8(packet[2])+256*quint8(packet[3]);
        if (!offset) { partial.clear(); id=packet[1]; }
        if (packet[1]!=id || offset!=partial.size() || offset+packet.size()-4>bins) {
            partial.clear();
            return {};
        }
        for (int i=4;i<packet.size();++i) {
            if (quint8(packet[i])>240) { partial.clear(); return {}; }
        }
        partial.append(packet.constData()+4,packet.size()-4);
        if (partial.size()!=bins) return {};
        QByteArray ready;
        ready.swap(partial);
        return ready;
    }
};
