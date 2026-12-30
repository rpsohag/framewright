#pragma once

#include "core/Types.h"

#include <QList>
#include <QString>
#include <functional>
#include <memory>
#include <vector>

namespace fw {

/// A microphone, as 48 kHz mono float. Used from one thread.
class AudioInput {
public:
    struct Device {
        QString id;
        QString name;
    };
    /// All that are connected, the default one first.
    [[nodiscard]] static QList<Device> devices();
    /// An empty id means the default one.
    [[nodiscard]] static std::unique_ptr<AudioInput> open(const QString& id, QString* error);
    /// Takes the place of the microphones, so that tests never listen to a real one.
    inline static std::function<std::unique_ptr<AudioInput>()> substitute;

    virtual ~AudioInput() = default;
    /// Waits a moment for more sound. `time` is when the first new sample was heard, on clock(). False if the device was lost.
    virtual bool read(std::vector<float>& samples, TimeUs& time) = 0;

    /// A steady clock that recording and playback share.
    [[nodiscard]] static TimeUs clock();
};

} // namespace fw
