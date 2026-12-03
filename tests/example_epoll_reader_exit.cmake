set(ENV{IRIS_FAULT} progressive-pool)
set(ENV{IRIS_MOCK_EVENT_ERROR_AFTER} 3)
execute_process(COMMAND "${EPOLL}" "${CTI}" test-serial
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
string(REGEX MATCHALL "Frame [0-9]+ \\(" frames "${output}")
list(LENGTH frames count)
if(NOT status STREQUAL "1" OR NOT count EQUAL 3 OR
   NOT error MATCHES "^iris_stream_wait_frame returned -[0-9]+: [^\n]+\nCapture reader exited\n$")
    message(FATAL_ERROR "epoll example returned ${status} after ${count} frames\n${output}\n${error}")
endif()
