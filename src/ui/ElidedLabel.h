#pragma once

// A label of one line that ends in "…" where there is no room, for names the user has
// chosen. The whole text is in the tooltip then, and always there for screen readers.

#include <QLabel>

namespace coreliquid {

class ElidedLabel : public QLabel {
public:
    explicit ElidedLabel(QWidget *parent = nullptr);

    QSize minimumSizeHint() const override;

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    bool isElided() const;
};

} // namespace coreliquid
