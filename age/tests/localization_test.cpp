#include "localization.h"
#include <cassert>
#include <cstring>
#include <cstdio>
int main(){unsigned checks=0;
  for(unsigned i=0;i<256;++i){const auto& l=locale::Select(i);assert(l.id==(i==16?16:1));++checks;
    for(unsigned j=0;j<locale::Count;++j){assert(l.text[j]&&*l.text[j]&&strlen(l.text[j])<256);++checks;}}
  assert(!strcmp(locale::Select(16).text[locale::AgePrefix],"Sim ma "));++checks;
  assert(!strcmp(locale::Select(16).text[locale::AgeSuffix]," lat"));++checks;
  assert(!strcmp(locale::Select(1).text[locale::AgePrefix],"Sim is "));++checks;
  assert(!strcmp(locale::Select(1).text[locale::AgeSuffix]," years old"));++checks;
  assert(!strcmp(locale::Select(16).text[locale::HeadTitle],"Prosz\xEA wybra\xE6 g\xB3ow\xEA"));++checks;
  printf("localization PASS %u checks, 256 language codes, 13 message keys\n",checks);
}
