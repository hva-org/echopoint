set(GAMES_DIR ${REPO_ROOT}/lib/Games)

add_executable(GamesTest
  SudokuTest.cpp
  MinesweeperTest.cpp
  Game2048Test.cpp
  KlondikeTest.cpp
  NonogramTest.cpp
  ${GAMES_DIR}/Sudoku.cpp
  ${GAMES_DIR}/Minesweeper.cpp
  ${GAMES_DIR}/Game2048.cpp
  ${GAMES_DIR}/Klondike.cpp
  ${GAMES_DIR}/Nonogram.cpp
)
target_include_directories(GamesTest PRIVATE ${GAMES_DIR})
target_link_libraries(GamesTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(GamesTest)
