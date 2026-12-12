#pragma once
#include <QFluent/TabBar.h>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace AegisNT {
// QFluent's tab strip and Qt's page stack keep the same pages in both renderers.
class FluentTabs : public QWidget {
public:
    explicit FluentTabs(QWidget *parent = nullptr) : QWidget(parent) {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        strip = new TabBar(this);
        strip->setAddButtonVisible(false);
        strip->setTabsClosable(false);
        strip->setMovable(false);
        strip->setScrollable(true);
        strip->setTabMinimumWidth(90);
        strip->setTabMaximumWidth(180);
        pages = new QStackedWidget(this);
        layout->addWidget(strip);
        layout->addWidget(pages, 1);
        connect(strip, &TabBar::currentChanged, pages, &QStackedWidget::setCurrentIndex);
    }
    int addTab(QWidget *page, const QString &title) {
        const int index = pages->addWidget(page);
        strip->addTab(QString::number(index), title);
        if (index == 0) strip->setCurrentIndex(0);
        return index;
    }
    void setCurrentIndex(int index) { strip->setCurrentIndex(index); }
    int currentIndex() const { return pages->currentIndex(); }
    QWidget *widget(int index) const { return pages->widget(index); }
    TabBar *tabBar() const { return strip; }
    void setDocumentMode(bool) {}
private:
    TabBar *strip;
    QStackedWidget *pages;
};
}
