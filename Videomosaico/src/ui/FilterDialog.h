#pragma once
#include "core/Filters.h"
#include <QDialog>

class FilterDialog : public QDialog {
public:
    FilterDialog(const FilterStep &step, QWidget *parent);
    FilterStep resultStep() const { return m_step; }
private:
    FilterStep m_step;
};
