(set-option! 'line-numbers 'relative)
(set-option! 'font-size 18)
(set-option! 'theme 'dark)
(register-command! 'greet "Insert a greeting"
  (lambda (arg) (insert-text! (string-append "Hello " arg "!"))))
(define-key! "C-c g" 'greet)
