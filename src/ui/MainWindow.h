#pragma once

// Placeholder shell. The real window - mode selector, live temperature,
// profile editor, inline error banner - is still to be built; see README.md
// ("Where things go") and interface.md section 14 for the checklist it has to
// satisfy.

#include <QMainWindow>

namespace coreliquid {

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
};

}  // namespace coreliquid
