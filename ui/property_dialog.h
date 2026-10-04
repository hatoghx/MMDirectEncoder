#pragma once

#include <windows.h>
#include "../config/encoder_config.h"

#include <string>
#include <vector>

INT_PTR ShowEncoderSettingsDialog(HWND hParent, EncoderConfig& config, int initialTab = 0);
INT_PTR ShowTemplateEditor(HWND hParent, EncoderConfig& config, std::wstring& name, const std::vector<std::wstring>& reserved, int ui_language);
