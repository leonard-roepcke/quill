#include "appfonts.h"

#include <QFontDatabase>

QStringList load_app_fonts()
{
    QStringList families;
    for (const auto& style : { "Regular", "Medium", "SemiBold" }) {
        const int id = QFontDatabase::addApplicationFont(QString(":/fonts/Outfit-%1.ttf").arg(style));
        families += QFontDatabase::applicationFontFamilies(id);
    }
    families.removeDuplicates();
    return families;
}
