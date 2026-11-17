@echo off
setlocal
cd /d "%~dp0"
echo PTX30W I2C COMMUNICATION TEST
echo Bench qualification is required before factory release.
echo Power the board from its approved supply and use the SM wake button.
echo Verify VDMCU is 3.3 V. Connect the qualified I2C fixture.
echo.
pause
py -3 ptx30w_test.py
set "test_exit=%errorlevel%"
echo.
if "%test_exit%"=="0" (
  echo RESULT: PASS - I2C communication only; RF and charging not tested.
) else if "%test_exit%"=="2" (
  echo RESULT: REVIEW - refer the board and log to engineering.
) else (
  echo RESULT: FAIL - check the test log, fixture, power, and board.
)
pause
exit /b %test_exit%
