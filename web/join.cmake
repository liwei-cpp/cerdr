# 把几个脚本合成一个：cmake -DTO=<结果> -P join.cmake <各个文件>。有的最后一行是没有换行的注释，不能直接连在一起
set(all "")
math(EXPR last "${CMAKE_ARGC} - 1")
foreach(i RANGE 4 ${last})
  file(READ "${CMAKE_ARGV${i}}" one)
  string(APPEND all "${one}\n;\n")
endforeach()
file(WRITE "${TO}" "${all}")
