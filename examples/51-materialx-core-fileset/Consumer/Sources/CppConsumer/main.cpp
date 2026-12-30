#include <MaterialXCore/Document.h>
#include <MaterialXCore/Util.h>

int main() {
    auto doc = MaterialX::createDocument();
    auto node = doc->addNode("constant", "answer", "float");
    node->setInputValue("value", 42.0f);
    return MaterialX::getVersionString() != "1.39.6" ||
           node->getInputValue("value")->asA<float>() != 42.0f;
}
