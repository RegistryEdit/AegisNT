#pragma once

#include <QJsonObject>
#include <QMap>
#include <QString>

namespace AegisNT {
struct AppContext {
  QMap<QString, QJsonObject> LanguageResources;
  QString ActiveLanguage = QStringLiteral("en_US");
};

inline AppContext &ApplicationContext() {
  static AppContext Context;
  return Context;
}
}
