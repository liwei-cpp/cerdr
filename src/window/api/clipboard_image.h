// 剪贴板里的图片：截图、网页上复制的图片，以及文件管理器里复制的图片文件。
#pragma once
#include <QJsonArray>

// 粘贴时应当按图片处理。表格和文档复制的内容往往同时带有画出来的图片，它们仍然按文字处理
bool clipboardHasImage();
// 其中的图片，格式与请求 image.save 的 images 相同。读不出来时为空
QJsonArray clipboardImages();
