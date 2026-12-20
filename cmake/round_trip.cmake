# ctest helper: speech.wav -> mondrian tx -> mondrian rx -> out.wav.
# Passes when the receiver locks and decodes the callsign that was sent.
file(MAKE_DIRECTORY "${WORK}")
execute_process(COMMAND "${CLI}" tx "${WEIGHTS}" "${SPEECH}" "${WORK}/onair.wav" W1AW FN31
                RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "mondrian tx failed (${rc}): ${err}")
endif()
execute_process(COMMAND "${CLI}" rx "${WEIGHTS}" "${WORK}/onair.wav" "${WORK}/out.wav"
                RESULT_VARIABLE rc ERROR_VARIABLE err)
message("${err}")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "mondrian rx failed (${rc})")
endif()
if(NOT err MATCHES "locked" OR NOT err MATCHES "station W1AW FN31")
  message(FATAL_ERROR "receiver did not lock or did not decode W1AW FN31")
endif()
file(SIZE "${WORK}/out.wav" size)
if(size LESS 100000)
  message(FATAL_ERROR "decoded speech is too short (${size} bytes)")
endif()
