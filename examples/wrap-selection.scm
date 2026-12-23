;; Load this trusted example using --init examples/wrap-selection.scm
(register-command! 'wrap-selection "Wrap the selected text in parentheses"
  (lambda (arg)
    (let ((text (selection-text)))
      (if text (insert-text! (string-append "(" text ")"))))))
(define-key! "F8" 'wrap-selection)
