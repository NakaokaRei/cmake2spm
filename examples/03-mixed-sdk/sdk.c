int sdk_core(void); int sdk_metrics(void);
int sdk_answer(void) { return sdk_core() + sdk_metrics(); }
