#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include "encoder_config.h"

struct EncoderTemplate {
    std::wstring id;
    std::wstring name;
    bool builtin = false;
    EncoderConfig settings;
};

std::vector<EncoderTemplate> GetBuiltinTemplates();
std::vector<EncoderTemplate> LoadUserTemplates();
bool SaveUserTemplates(const std::vector<EncoderTemplate>& templates);
std::vector<EncoderTemplate> GetAllTemplates();
bool ExportTemplates(const std::wstring& path, const std::vector<EncoderTemplate>& templates);
bool ImportTemplates(const std::wstring& path, std::vector<EncoderTemplate>& out);

std::wstring TemplateDisplayName(const EncoderTemplate& t, bool english);
std::wstring UserTemplateId(const std::wstring& name);
std::wstring GetDefaultTemplateId();
void SetDefaultTemplateId(const std::wstring& id);
const EncoderTemplate* FindTemplate(const std::vector<EncoderTemplate>& templates, const std::wstring& id);

void ApplyTemplate(EncoderConfig& target, const EncoderConfig& source);
bool TemplateMatches(const EncoderConfig& current, const EncoderConfig& source);
void ApplyDefaultTemplate(EncoderConfig& cfg);
std::wstring DescribeTemplate(const EncoderConfig& cfg, bool english);
