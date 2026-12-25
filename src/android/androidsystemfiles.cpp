#include "../systemfiles.h"

#include <QCoreApplication>
#include <QJniObject>

Q_DECLARE_JNI_CLASS(StorageFiles, "io/github/leonardroepcke/quill/StorageFiles")
Q_DECLARE_JNI_CLASS(DocumentSender, "io/github/leonardroepcke/quill/DocumentSender")

namespace {

QtJniTypes::Context context()
{
    return QNativeInterface::QAndroidApplication::context();
}

}

bool storage_granted()
{
    return QtJniTypes::StorageFiles::callStaticMethod<jboolean>("isGranted");
}

void request_storage()
{
    QtJniTypes::StorageFiles::callStaticMethod<void>("request", context());
}

void announce_written_file(const QString& path)
{
    if (path.startsWith("/storage/"))
        QtJniTypes::StorageFiles::callStaticMethod<void>("scan", context(), path);
}

bool can_send_files()
{
    return true;
}

bool send_file(const QString& path)
{
    return QtJniTypes::DocumentSender::callStaticMethod<jboolean>("send", context(), path);
}
