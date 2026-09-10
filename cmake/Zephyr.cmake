#********************************************************************
#        _       _         _
#  _ __ | |_  _ | |  __ _ | |__   ___
# | '__|| __|(_)| | / _` || '_ \ / __|
# | |   | |_  _ | || (_| || |_) |\__ \
# |_|    \__|(_)|_| \__,_||_.__/ |___/
#
# www.rt-labs.com
# Copyright 2026 rt-labs AB, Sweden.
#
# This software is licensed under the terms of the BSD 3-clause
# license. See the file LICENSE distributed with this software for
# full license information.
#*******************************************************************/

# install(EXPORT) rejects the Zephyr targets we link against
set(CMAKE_SKIP_INSTALL_RULES ON)

add_subdirectory(src/zephyr)

set (OSAL_DEFAULT_SYSTEM
  osal-zephyr
  CACHE STRING ${OSAL_DEFAULT_SYSTEM_HELP_STRING})
