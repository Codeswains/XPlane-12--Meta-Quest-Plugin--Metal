#pragma once

#include <string>

namespace vr_image_client
{

class MessageBox
{
public:
    static void ShowMessageBox(const std::string &title, const std::string &message);
};

} // namespace vr_image_client

